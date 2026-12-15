#include "hle_game_hooks.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace inotia3 {

namespace {

constexpr uint32_t UICTRL_LIST_OFF_COUNT = 0x0cu;
constexpr uint32_t UICTRL_LIST_OFF_ENTRIES = 0x10u;
constexpr uint32_t UICTRL_ENTRY_STRIDE = 0x2cu;
constexpr uint32_t UICTRL_OFF_CENTER_X = 0x0cu;
constexpr uint32_t UICTRL_OFF_CENTER_Y = 0x10u;
constexpr uint32_t UICTRL_OFF_WIDTH = 0x14u;
constexpr uint32_t UICTRL_OFF_HEIGHT = 0x18u;
constexpr uint32_t UICTRL_OFF_DRAW_CB = 0x24u;
constexpr uint32_t UICTRL_OFF_CLICK_CB = 0x28u;

constexpr int SHORTCUT_BAR_SLOTS = 12;
constexpr uint32_t SHORTCUT_ENTRY_BYTES = 12u;
constexpr uint16_t SAVE_BACKUP_TIMER_SENTINEL = 200u;

constexpr uint32_t OFF_STATE = 0x00u;
constexpr uint32_t OFF_BASE_X = 0x08u;
constexpr uint32_t OFF_BASE_Y = 0x0cu;
constexpr uint32_t OFF_BASE_W = 0x18u;
constexpr uint32_t OFF_BASE_H = 0x1cu;
constexpr uint32_t OFF_DRAW_X = 0x28u;
constexpr uint32_t OFF_DRAW_Y = 0x2cu;
constexpr uint32_t OFF_SCALED_W = 0x30u;
constexpr uint32_t OFF_SCALED_H = 0x34u;
constexpr uint32_t OFF_SCALE = 0x54u;

constexpr int32_t GUEST_SCREEN_W = 480;
constexpr int32_t GUEST_SCREEN_H = 320;
constexpr int32_t HIDDEN_COORD = -200;

bool isSaveSlotFilename(const std::string& name) {
    size_t slash = name.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? name : name.substr(slash + 1);
    std::string low = base;
    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (low.rfind("save", 0) != 0) return false;
    if (low.size() < 9 || low.substr(low.size() - 4) != ".dat") return false;
    for (size_t i = 4; i < low.size() - 4; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(low[i]))) return false;
    }
    return true;
}

std::string slotLabelFor(int slot) {
    switch (slot) {
        case 1: return "Menu";
        case 2: return "Map";
        case 3: return "Slot 6";
        case 4: return "Slot 5";
        case 5: return "Slot 4";
        case 6: return "Slot 3";
        case 7: return "Slot 2";
        case 8: return "Slot 1";
        case 9: return "Party 1";
        case 10: return "Party 2";
        case 11: return "Party 3";
        case 12: return "D-Pad";
        case 13: return "Attack";
        case 14: return "Shop";
        default: return "Slot " + std::to_string(slot);
    }
}

std::pair<int32_t, int32_t> fallbackBaseDims(int slot) {
    switch (slot) {
        case 1: case 14: return {45, 45};
        case 2: return {41, 34};
        case 3: case 4: case 5: case 6: case 7: case 8: return {49, 49};
        case 9: case 10: case 11: return {66, 45};
        case 12: return {111, 111};
        case 13: return {76, 76};
        default: return {48, 48};
    }
}

int32_t clampScale(int32_t s) {
    return std::clamp(s, 55, 140);
}

} // namespace

// === NativeVpLayoutController ===

NativeVpLayoutController::NativeVpLayoutController(ArmCpu& cpu, const LoadedElf& elf, NativeLayoutPreset preset)
    : cpu_(cpu), preset_(preset) {
    auto it = elf.exportsByName.find("gVpControl");
    gVpControlAddr_ = (it != elf.exportsByName.end()) ? it->second : 0u;
}

void NativeVpLayoutController::captureOriginalSlots() {
    if (!gVpControlAddr_) return;
    originalSlots_.clear();
    for (int slot = 1; slot < kVpSlotCount; ++slot) {
        uint32_t base = gVpControlAddr_ + static_cast<uint32_t>(slot) * kVpStructStride;
        auto fb = fallbackBaseDims(slot);
        int32_t rawBaseW = cpu_.readS32(base + OFF_BASE_W);
        int32_t rawBaseH = cpu_.readS32(base + OFF_BASE_H);
        int32_t rawScale = cpu_.readS32(base + OFF_SCALE);
        originalSlots_[slot] = CapturedVpSlot{
            slot,
            cpu_.readS32(base + OFF_STATE),
            cpu_.readS32(base + OFF_BASE_X),
            cpu_.readS32(base + OFF_BASE_Y),
            rawBaseW > 0 ? rawBaseW : fb.first,
            rawBaseH > 0 ? rawBaseH : fb.second,
            rawScale > 0 ? rawScale : 100
        };
    }
    captured_ = true;
}

void NativeVpLayoutController::setPreset(NativeLayoutPreset preset, bool clearOverrides) {
    preset_ = preset;
    if (clearOverrides) overrides_.clear();
    applyActiveLayout();
}

bool NativeVpLayoutController::getPresetBaseForSlot(int slot, NativeVpSlotOverride& out) const {
    if (preset_ == NativeLayoutPreset::RgdsClean) {
        // On Anbernic RG DS Plus, Bottom Screen handles Minimap, Party Cards, Skills & Menu triggers,
        // so Top Screen renders 100% pure unobstructed Inotia 3 gameplay!
        out = NativeVpSlotOverride{HIDDEN_COORD, HIDDEN_COORD, 100, false};
        return true;
    }
    if (preset_ == NativeLayoutPreset::PcDiablo) {
        switch (slot) {
            case 1: out = {4, 132, 76, true}; return true;
            case 2: out = {435, 4, 100, true}; return true;
            case 9: out = {4, 4, 84, true}; return true;
            case 10: out = {4, 46, 84, true}; return true;
            case 11: out = {4, 88, 84, true}; return true;
            case 12: case 14: out = {HIDDEN_COORD, HIDDEN_COORD, 100, false}; return true;
            case 13: out = {64, 267, 62, true}; return true;
            case 8: out = {138, 276, 78, true}; return true;
            case 7: out = {180, 276, 78, true}; return true;
            case 6: out = {222, 276, 78, true}; return true;
            case 5: out = {264, 276, 78, true}; return true;
            case 4: out = {306, 276, 78, true}; return true;
            case 3: out = {348, 276, 78, true}; return true;
            default: return false;
        }
    }
    auto it = originalSlots_.find(slot);
    if (it == originalSlots_.end()) return false;
    out = {it->second.x, it->second.y, it->second.scale, true};
    return true;
}

void NativeVpLayoutController::applyActiveLayout() {
    if (!gVpControlAddr_ || !captured_) return;
    hiddenSlots_.clear();
    for (int slot = 1; slot < kVpSlotCount; ++slot) {
        auto it = originalSlots_.find(slot);
        if (it == originalSlots_.end()) continue;
        const CapturedVpSlot& orig = it->second;

        NativeVpSlotOverride def{orig.x, orig.y, orig.scale, true};
        getPresetBaseForSlot(slot, def);
        auto oit = overrides_.find(slot);
        int32_t baseX = (oit != overrides_.end()) ? oit->second.x : def.x;
        int32_t baseY = (oit != overrides_.end()) ? oit->second.y : def.y;
        int32_t scale = clampScale((oit != overrides_.end()) ? oit->second.scale : def.scale);
        bool visible = (oit != overrides_.end()) ? oit->second.visible : def.visible;

        uint32_t slotPtr = gVpControlAddr_ + static_cast<uint32_t>(slot) * kVpStructStride;
        if (!visible) {
            hiddenSlots_.insert(slot);
            cpu_.writeU32(slotPtr + OFF_BASE_X, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_BASE_Y, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_DRAW_X, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_DRAW_Y, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_SCALED_W, 0u);
            cpu_.writeU32(slotPtr + OFF_SCALED_H, 0u);
            cpu_.writeU32(slotPtr + OFF_SCALE, static_cast<uint32_t>(scale));
            continue;
        }

        int32_t sw = std::max(12, (orig.baseW * scale + 50) / 100);
        int32_t sh = std::max(12, (orig.baseH * scale + 50) / 100);
        int32_t cx = std::clamp(baseX, 0, GUEST_SCREEN_W - sw);
        int32_t cy = std::clamp(baseY, 0, GUEST_SCREEN_H - sh);
        cpu_.writeU32(slotPtr + OFF_BASE_X, static_cast<uint32_t>(cx));
        cpu_.writeU32(slotPtr + OFF_BASE_Y, static_cast<uint32_t>(cy));
        cpu_.writeU32(slotPtr + OFF_DRAW_X, static_cast<uint32_t>(cx));
        cpu_.writeU32(slotPtr + OFF_DRAW_Y, static_cast<uint32_t>(cy));
        cpu_.writeU32(slotPtr + OFF_SCALED_W, static_cast<uint32_t>(sw));
        cpu_.writeU32(slotPtr + OFF_SCALED_H, static_cast<uint32_t>(sh));
        cpu_.writeU32(slotPtr + OFF_SCALE, static_cast<uint32_t>(scale));
    }
}

void NativeVpLayoutController::applySkillEquipLayout(bool showAllOriginal) {
    if (!gVpControlAddr_ || !captured_) return;
    hiddenSlots_.clear();
    for (int slot = 1; slot < kVpSlotCount; ++slot) {
        auto it = originalSlots_.find(slot);
        if (it == originalSlots_.end()) continue;
        const CapturedVpSlot& orig = it->second;
        bool visible = showAllOriginal || (slot >= 3 && slot <= 8);
        uint32_t slotPtr = gVpControlAddr_ + static_cast<uint32_t>(slot) * kVpStructStride;
        int32_t scale = clampScale(orig.scale);
        if (!visible) {
            hiddenSlots_.insert(slot);
            cpu_.writeU32(slotPtr + OFF_BASE_X, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_BASE_Y, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_DRAW_X, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_DRAW_Y, static_cast<uint32_t>(HIDDEN_COORD));
            cpu_.writeU32(slotPtr + OFF_SCALED_W, 0u);
            cpu_.writeU32(slotPtr + OFF_SCALED_H, 0u);
            cpu_.writeU32(slotPtr + OFF_SCALE, static_cast<uint32_t>(scale));
            continue;
        }
        int32_t sw = std::max(12, (orig.baseW * scale + 50) / 100);
        int32_t sh = std::max(12, (orig.baseH * scale + 50) / 100);
        int32_t cx = std::clamp(orig.x, 0, GUEST_SCREEN_W - sw);
        int32_t cy = std::clamp(orig.y, 0, GUEST_SCREEN_H - sh);
        cpu_.writeU32(slotPtr + OFF_BASE_X, static_cast<uint32_t>(cx));
        cpu_.writeU32(slotPtr + OFF_BASE_Y, static_cast<uint32_t>(cy));
        cpu_.writeU32(slotPtr + OFF_DRAW_X, static_cast<uint32_t>(cx));
        cpu_.writeU32(slotPtr + OFF_DRAW_Y, static_cast<uint32_t>(cy));
        cpu_.writeU32(slotPtr + OFF_SCALED_W, static_cast<uint32_t>(sw));
        cpu_.writeU32(slotPtr + OFF_SCALED_H, static_cast<uint32_t>(sh));
        cpu_.writeU32(slotPtr + OFF_SCALE, static_cast<uint32_t>(scale));
    }
}

NativeVpSlotInfo NativeVpLayoutController::getSlotRect(int slot) const {
    NativeVpSlotInfo info;
    if (!gVpControlAddr_ || slot < 1 || slot >= kVpSlotCount) return info;
    uint32_t base = gVpControlAddr_ + static_cast<uint32_t>(slot) * kVpStructStride;
    auto fb = fallbackBaseDims(slot);
    auto it = originalSlots_.find(slot);

    info.slot = slot;
    info.label = slotLabelFor(slot);
    info.x = cpu_.readS32(base + OFF_DRAW_X);
    info.y = cpu_.readS32(base + OFF_DRAW_Y);
    info.width = cpu_.readS32(base + OFF_SCALED_W);
    info.height = cpu_.readS32(base + OFF_SCALED_H);
    info.centerX = info.x + info.width / 2;
    info.centerY = info.y + info.height / 2;
    info.baseW = (it != originalSlots_.end()) ? it->second.baseW : (cpu_.readS32(base + OFF_BASE_W) ? cpu_.readS32(base + OFF_BASE_W) : fb.first);
    info.baseH = (it != originalSlots_.end()) ? it->second.baseH : (cpu_.readS32(base + OFF_BASE_H) ? cpu_.readS32(base + OFF_BASE_H) : fb.second);
    info.scale = cpu_.readS32(base + OFF_SCALE) ? cpu_.readS32(base + OFF_SCALE) : 100;
    info.visible = (hiddenSlots_.count(slot) == 0) && info.width > 0 && info.height > 0 && info.x >= 0 && info.y >= 0;
    return info;
}

std::vector<NativeVpSlotInfo> NativeVpLayoutController::getSlotRects() const {
    std::vector<NativeVpSlotInfo> out;
    out.reserve(kVpSlotCount - 1);
    for (int slot = 1; slot < kVpSlotCount; ++slot) {
        out.push_back(getSlotRect(slot));
    }
    return out;
}

// === DiabloMovementController ===

DiabloMovementController::DiabloMovementController(ArmCpu& cpu, const LoadedElf& elf) : cpu_(cpu) {
    auto get = [&](const std::string& name) -> uint32_t {
        auto it = elf.exportsByName.find(name);
        return it != elf.exportsByName.end() ? it->second : 0u;
    };
    syms_.PLAYER_pActivePlayer = get("PLAYER_pActivePlayer");
    syms_.MAP_nID = get("MAP_nID");
    syms_.MAP_nW = get("MAP_nW");
    syms_.MAP_nH = get("MAP_nH");
    syms_.MAP_nFocusX = get("MAP_nFocusX");
    syms_.MAP_nFocusY = get("MAP_nFocusY");
    syms_.MAP_IsBlockingByPixel = get("MAP_IsBlockingByPixel");
    syms_.CHAR_SearchPathAsLocation = get("CHAR_SearchPathAsLocation");
    syms_.CHAR_MoveAsPath = get("CHAR_MoveAsPath");
    syms_.CHAR_RemovePath = get("CHAR_RemovePath");
    syms_.CHARSYSTEM_FindByLocation = get("CHARSYSTEM_FindByLocation");
    syms_.CHAR_SetTarget = get("CHAR_SetTarget");
    syms_.CHAR_SearchPathAsTarget = get("CHAR_SearchPathAsTarget");
    syms_.STATE_nState = get("STATE_nState");
    syms_.GAMESTATE_nState = get("GAMESTATE_nState");
    syms_.POPUPMSG_bOn = get("POPUPMSG_bOn");
    syms_.NPCPopup = get("NPCPopup");
    syms_.isChoicePopupActive = get("isChoicePopupActive");
    syms_.WipeOutPopup = get("WipeOutPopup");
    syms_.GAMEPLAY_GoMapLinkByChar = get("GAMEPLAY_GoMapLinkByChar");
    syms_.GAMEPLAY_CheckMapLink = get("GAMEPLAY_CheckMapLink");
    syms_.CHAR_SetDirection = get("CHAR_SetDirection");
    syms_.CHAR_Move = get("CHAR_Move");
    syms_.CHAR_GetAttr = get("CHAR_GetAttr");
    syms_.UTIL_GetDirection = get("UTIL_GetDirection");
    syms_.SAVE_IsOK = get("SAVE_IsOK");
    syms_.SAVE_Save = get("SAVE_Save");
    syms_.EVTSYSTEM_CheckAllEvent = get("EVTSYSTEM_CheckAllEvent");
    syms_.CHAR_StartActionID = get("CHAR_StartActionID");
    syms_.CHAR_SetActionID = get("CHAR_SetActionID");
    syms_.handleCletEvent_Key = get("handleCletEvent_Key");
    syms_.KEYSET_nData = get("KEYSET_nData");
    syms_.KEY_bPressed = get("KEY_bPressed");
    syms_.KEY_nCode = get("KEY_nCode");
}

uint32_t DiabloMovementController::getActivePlayerPtr() const {
    return syms_.PLAYER_pActivePlayer ? cpu_.readU32(syms_.PLAYER_pActivePlayer) : 0u;
}

bool DiabloMovementController::isPopupActive() const {
    return (syms_.POPUPMSG_bOn && cpu_.readU8(syms_.POPUPMSG_bOn) != 0) ||
           (syms_.NPCPopup && cpu_.readU8(syms_.NPCPopup) != 0) ||
           (syms_.isChoicePopupActive && cpu_.readU8(syms_.isChoicePopupActive) != 0) ||
           (syms_.WipeOutPopup && cpu_.readU8(syms_.WipeOutPopup) != 0);
}

bool DiabloMovementController::isInGameplayField() const {
    int16_t state = syms_.STATE_nState ? cpu_.readS16(syms_.STATE_nState) : 0;
    int32_t gs = syms_.GAMESTATE_nState ? cpu_.readS32(syms_.GAMESTATE_nState) : 0;
    return state == 7 && gs == 2 && !isPopupActive();
}

std::pair<int32_t, int32_t> DiabloMovementController::getMapBoundsPx() const {
    int32_t wTiles = syms_.MAP_nW ? std::max(1, cpu_.readS32(syms_.MAP_nW)) : 30;
    int32_t hTiles = syms_.MAP_nH ? std::max(1, cpu_.readS32(syms_.MAP_nH)) : 20;
    return {wTiles * 16, hTiles * 16};
}

std::pair<int32_t, int32_t> DiabloMovementController::screenToWorld(int32_t gx, int32_t gy) const {
    int32_t focusX = syms_.MAP_nFocusX ? cpu_.readS32(syms_.MAP_nFocusX) : 240;
    int32_t focusY = syms_.MAP_nFocusY ? cpu_.readS32(syms_.MAP_nFocusY) : 160;
    auto [wPx, hPx] = getMapBoundsPx();
    int32_t maxW = std::max(0, wPx - 1);
    int32_t maxH = std::max(0, hPx - 1);
    return {
        std::clamp(gx - 240 + focusX, 0, maxW),
        std::clamp(gy - 160 + focusY, 0, maxH)
    };
}

bool DiabloMovementController::isBlocking(int32_t worldX, int32_t worldY) const {
    if (!syms_.MAP_IsBlockingByPixel) return false;
    return cpu_.callFunction(syms_.MAP_IsBlockingByPixel,
                             {static_cast<uint32_t>(worldX), static_cast<uint32_t>(worldY)}) != 0;
}

bool DiabloMovementController::findNearestWalkable(int32_t worldX, int32_t worldY, int32_t& outX, int32_t& outY) const {
    auto [wPx, hPx] = getMapBoundsPx();
    int32_t maxW = std::max(0, wPx - 1);
    int32_t maxH = std::max(0, hPx - 1);
    int32_t cx = std::clamp(worldX, 0, maxW);
    int32_t cy = std::clamp(worldY, 0, maxH);
    if (!isBlocking(cx, cy)) {
        outX = cx; outY = cy;
        return true;
    }
    static constexpr int32_t kRadii[] = {8, 16, 24, 32, 48};
    static constexpr int32_t kDirs[8][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
    for (int32_t r : kRadii) {
        for (const auto& d : kDirs) {
            int32_t nx = std::clamp(cx + d[0] * r, 0, maxW);
            int32_t ny = std::clamp(cy + d[1] * r, 0, maxH);
            if (!isBlocking(nx, ny)) {
                outX = nx; outY = ny;
                return true;
            }
        }
    }
    return false;
}

uint32_t DiabloMovementController::findEntityNear(int32_t worldX, int32_t worldY, uint32_t ignorePtr) const {
    if (!syms_.CHARSYSTEM_FindByLocation) return 0u;
    static constexpr int32_t kOffsets[9][2] = {{0,0},{8,0},{-8,0},{0,8},{0,-8},{12,12},{-12,-12},{12,-12},{-12,12}};
    for (const auto& o : kOffsets) {
        uint32_t ptr = static_cast<uint32_t>(cpu_.callFunction(syms_.CHARSYSTEM_FindByLocation,
            {static_cast<uint32_t>(worldX + o[0]), static_cast<uint32_t>(worldY + o[1])}));
        if (ptr != 0u && ptr != ignorePtr) return ptr;
    }
    return 0u;
}

DiabloClickResult DiabloMovementController::issueClickCommand(int32_t gx, int32_t gy, bool allowTarget) {
    uint32_t pAct = getActivePlayerPtr();
    if (!isInGameplayField() || pAct == 0u || !syms_.CHAR_SearchPathAsLocation) {
        return {false, DiabloMovementMode::Idle, 0, 0, 0u};
    }
    auto [worldX, worldY] = screenToWorld(gx, gy);
    int32_t mapId = syms_.MAP_nID ? cpu_.readS32(syms_.MAP_nID) : -1;
    int16_t px = cpu_.readS16(pAct + 2u);
    int16_t py = cpu_.readS16(pAct + 4u);

    if (allowTarget) {
        uint32_t targetPtr = findEntityNear(worldX, worldY, pAct);
        if (targetPtr != 0u) {
            if (syms_.CHAR_SetTarget) cpu_.callFunction(syms_.CHAR_SetTarget, {pAct, targetPtr});
            int32_t pathOk = 0;
            if (syms_.CHAR_SearchPathAsTarget) {
                pathOk = cpu_.callFunction(syms_.CHAR_SearchPathAsTarget, {pAct, targetPtr});
            }
            int16_t tx = cpu_.readS16(targetPtr + 2u);
            int16_t ty = cpu_.readS16(targetPtr + 4u);
            if (pathOk == 0 && tx > 0 && ty > 0) {
                pathOk = cpu_.callFunction(syms_.CHAR_SearchPathAsLocation,
                                           {pAct, static_cast<uint32_t>(tx), static_cast<uint32_t>(ty)});
            }
            if (pathOk != 0) {
                active_ = true; mode_ = DiabloMovementMode::ChaseTarget;
                destX_ = tx; destY_ = ty; targetPtr_ = targetPtr; mapId_ = mapId;
                playerPtr_ = pAct; lastPlayerX_ = px; lastPlayerY_ = py; stuckTicks_ = 0;
                return {true, DiabloMovementMode::ChaseTarget, tx, ty, targetPtr};
            }
        }
    }

    return issueWorldMove(worldX, worldY);
}

DiabloClickResult DiabloMovementController::issueWorldMove(int32_t worldX, int32_t worldY) {
    uint32_t pAct = getActivePlayerPtr();
    if (!isInGameplayField() || pAct == 0u || !syms_.CHAR_SearchPathAsLocation) {
        return {false, DiabloMovementMode::Idle, worldX, worldY, 0u};
    }
    int32_t wx = 0, wy = 0;
    if (!findNearestWalkable(worldX, worldY, wx, wy)) {
        return {false, DiabloMovementMode::Idle, worldX, worldY, 0u};
    }
    int32_t ok = cpu_.callFunction(syms_.CHAR_SearchPathAsLocation,
                                   {pAct, static_cast<uint32_t>(wx), static_cast<uint32_t>(wy)});
    if (ok == 0) {
        cancel();
        return {false, DiabloMovementMode::Idle, wx, wy, 0u};
    }
    active_ = true;
    mode_ = DiabloMovementMode::WalkPoint;
    destX_ = wx;
    destY_ = wy;
    targetPtr_ = 0u;
    mapId_ = syms_.MAP_nID ? cpu_.readS32(syms_.MAP_nID) : -1;
    playerPtr_ = pAct;
    lastPlayerX_ = cpu_.readS16(pAct + 2u);
    lastPlayerY_ = cpu_.readS16(pAct + 4u);
    stuckTicks_ = 0;
    cornerSlideAttempted_ = false;
    resumeDestAfterSlide_ = false;
    return {true, DiabloMovementMode::WalkPoint, wx, wy, 0u};
}

bool DiabloMovementController::tryTriggerMapLink(uint32_t pAct, int dx, int dy) {
    if (!pAct || !syms_.GAMEPLAY_GoMapLinkByChar) return false;
    int16_t px = cpu_.readS16(pAct + 2u);
    int16_t py = cpu_.readS16(pAct + 4u);
    uint32_t tileX = static_cast<uint32_t>(std::max<int>(0, px >> 4));
    uint32_t tileY = static_cast<uint32_t>(std::max<int>(0, py >> 4));
    if (cpu_.callFunction(syms_.GAMEPLAY_GoMapLinkByChar, {pAct, tileX, tileY, 1u}) != 0) {
        resetState();
        return true;
    }
    (void)dx;
    (void)dy;
    return false;
}

void DiabloMovementController::advanceWalkAnimFrame(uint32_t pAct) {
    if (!pAct) return;
    uint32_t pCurAct = cpu_.readU32(pAct + 0x1ccu);
    if ((pCurAct == 0u || cpu_.readU16(pCurAct) != 1u) && syms_.CHAR_StartActionID) {
        cpu_.callFunction(syms_.CHAR_StartActionID, {pAct, 1u});
        pCurAct = cpu_.readU32(pAct + 0x1ccu);
    }
    if (pCurAct) {
        uint8_t frameCount = cpu_.readU8(pCurAct + 6u);
        if (frameCount > 0u) {
            walkFrame_ = static_cast<uint8_t>((walkFrame_ + 1u) % frameCount);
            cpu_.writeU8(pAct + 0x1d8u, walkFrame_);
            cpu_.writeU8(pAct + 0x1d9u, walkFrame_);
            cpu_.writeU8(pAct + 0x1dau, 0u);
        }
    }
    cpu_.writeU8(pAct + 0x1f4u, 0u);
}

void DiabloMovementController::resetWalkAnimToIdle(uint32_t pAct) {
    walkFrame_ = 0u;
    if (!pAct) return;
    cpu_.writeU8(pAct + 0x1d8u, 0u);
    cpu_.writeU8(pAct + 0x1d9u, 0u);
    cpu_.writeU8(pAct + 0x1dau, 0u);
    cpu_.writeU8(pAct + 0x1f4u, 0u);
    if (syms_.CHAR_SetActionID) {
        uint32_t pCurAct = cpu_.readU32(pAct + 0x1ccu);
        if (pCurAct && cpu_.readU16(pCurAct) == 1u) {
            cpu_.callFunction(syms_.CHAR_SetActionID, {pAct, 0u, 0u});
        }
    }
}

void DiabloMovementController::setHeldDirection(int dx, int dy, float analogX, float analogY) {
    heldDx_ = dx;
    heldDy_ = dy;

    if (syms_.handleCletEvent_Key && syms_.KEYSET_nData) {
        int desiredDir = -1;
        if (dx != 0 || dy != 0) {
            if (dx != 0 && dy == 0) {
                desiredDir = (dx < 0) ? 0 : 1;
            } else if (dy != 0 && dx == 0) {
                desiredDir = (dy < 0) ? 2 : 3;
            } else {
                float absX = std::abs(analogX);
                float absY = std::abs(analogY);
                if (heldNativeDir_ == 0 || heldNativeDir_ == 1) absX += 0.12f;
                else if (heldNativeDir_ == 2 || heldNativeDir_ == 3) absY += 0.12f;
                if (absX >= absY) desiredDir = (dx < 0) ? 0 : 1;
                else desiredDir = (dy < 0) ? 2 : 3;
            }
        }
        if (desiredDir != heldNativeDir_) {
            if (heldNativeDir_ >= 0) {
                uint32_t oldKey = cpu_.readU32(syms_.KEYSET_nData + static_cast<uint32_t>(heldNativeDir_) * 4u);
                cpu_.callFunction(syms_.handleCletEvent_Key, {3u, oldKey});
            }
            if (desiredDir >= 0 && isInGameplayField()) {
                if (active_) {
                    int savedDx = heldDx_;
                    int savedDy = heldDy_;
                    cancel();
                    heldDx_ = savedDx;
                    heldDy_ = savedDy;
                }
                uint32_t newKey = cpu_.readU32(syms_.KEYSET_nData + static_cast<uint32_t>(desiredDir) * 4u);
                cpu_.callFunction(syms_.handleCletEvent_Key, {2u, newKey});
                wasWalking_ = true;
            }
            heldNativeDir_ = desiredDir;
        }
        if (desiredDir < 0 && wasWalking_) {
            wasWalking_ = false;
            resetWalkAnimToIdle(getActivePlayerPtr());
        }
        return;
    }

    if (dx == 0 && dy == 0 && wasWalking_) {
        wasWalking_ = false;
        resetWalkAnimToIdle(getActivePlayerPtr());
    }
}

void DiabloMovementController::clearHeldDirection() {
    setHeldDirection(0, 0, 0.0f, 0.0f);
}

void DiabloMovementController::syncNativeHeldKeyBeforeTick() {
    if (heldNativeDir_ < 0) return;
    if (!isInGameplayField()) {
        clearHeldDirection();
        return;
    }
    if (syms_.handleCletEvent_Key && syms_.KEYSET_nData) {
        if (syms_.KEY_bPressed && cpu_.readU8(syms_.KEY_bPressed) == 0u) {
            uint32_t k = cpu_.readU32(syms_.KEYSET_nData + static_cast<uint32_t>(heldNativeDir_) * 4u);
            cpu_.callFunction(syms_.handleCletEvent_Key, {2u, k});
        }
    } else if (heldDx_ != 0 || heldDy_ != 0) {
        stepHeldDirection();
    }
}

bool DiabloMovementController::stepHeldDirection() {
    if (heldDx_ == 0 && heldDy_ == 0) return false;
    if (!isInGameplayField()) return false;
    return stepInDirection(heldDx_, heldDy_);
}

bool DiabloMovementController::stepInDirection(int dx, int dy) {
    uint32_t pAct = getActivePlayerPtr();
    if (!isInGameplayField() || pAct == 0u) return false;
    if (dx == 0 && dy == 0) return false;

    if (syms_.CHAR_Move && syms_.UTIL_GetDirection) {
        if (active_) cancel();
        if (tryTriggerMapLink(pAct, dx, dy)) return true;
        uint32_t dir = static_cast<uint32_t>(cpu_.callFunction(
            syms_.UTIL_GetDirection, {0u, 0u, static_cast<uint32_t>(dx), static_cast<uint32_t>(dy)}));
        uint32_t speed = syms_.CHAR_GetAttr
            ? static_cast<uint32_t>(cpu_.callFunction(syms_.CHAR_GetAttr, {pAct, 0x25u}))
            : 4u;
        if (speed == 0u) speed = 4u;
        if (syms_.CHAR_StartActionID) {
            uint32_t pCurAct = cpu_.readU32(pAct + 0x1ccu);
            uint16_t curActId = pCurAct ? cpu_.readU16(pCurAct) : 0u;
            if (curActId != 1u) {
                cpu_.callFunction(syms_.CHAR_StartActionID, {pAct, 1u});
            }
        }
        wasWalking_ = true;
        if (syms_.CHAR_SetDirection) {
            cpu_.callFunction(syms_.CHAR_SetDirection, {pAct, dir});
        }
        int16_t oldX = cpu_.readS16(pAct + 2u);
        int16_t oldY = cpu_.readS16(pAct + 4u);
        cpu_.callFunction(syms_.CHAR_Move, {pAct, dir, speed, 0u});
        if (tryTriggerMapLink(pAct, dx, dy)) return true;

        int16_t newX = cpu_.readS16(pAct + 2u);
        int16_t newY = cpu_.readS16(pAct + 4u);
        if (newX == oldX && newY == oldY) {
            int alt[2][2] = {{dx, 0}, {0, dy}};
            if (dx != 0 && dy == 0) {
                alt[0][0] = dx; alt[0][1] = 16;
                alt[1][0] = dx; alt[1][1] = -16;
            } else if (dx == 0 && dy != 0) {
                alt[0][0] = 16;  alt[0][1] = dy;
                alt[1][0] = -16; alt[1][1] = dy;
            }
            for (const auto& a : alt) {
                if (a[0] == 0 && a[1] == 0) continue;
                uint32_t altDir = static_cast<uint32_t>(cpu_.callFunction(
                    syms_.UTIL_GetDirection, {0u, 0u, static_cast<uint32_t>(a[0]), static_cast<uint32_t>(a[1])}));
                if (syms_.CHAR_SetDirection) {
                    cpu_.callFunction(syms_.CHAR_SetDirection, {pAct, altDir});
                }
                cpu_.callFunction(syms_.CHAR_Move, {pAct, altDir, speed, 0u});
                if (tryTriggerMapLink(pAct, a[0], a[1])) return true;
                int16_t ax = cpu_.readS16(pAct + 2u);
                int16_t ay = cpu_.readS16(pAct + 4u);
                if (ax != oldX || ay != oldY) {
                    advanceWalkAnimFrame(pAct);
                    return true;
                }
            }
            advanceWalkAnimFrame(pAct);
            return false;
        }
        advanceWalkAnimFrame(pAct);
        return true;
    }

    if (!syms_.CHAR_SearchPathAsLocation) return false;
    double len = std::hypot(static_cast<double>(dx), static_cast<double>(dy));
    if (len < 1e-6) len = 1.0;
    int16_t px = cpu_.readS16(pAct + 2u);
    int16_t py = cpu_.readS16(pAct + 4u);
    int32_t goalX = static_cast<int32_t>(std::lround(px + (dx / len) * 24.0));
    int32_t goalY = static_cast<int32_t>(std::lround(py + (dy / len) * 24.0));
    int32_t wx = 0, wy = 0;
    if (!findNearestWalkable(goalX, goalY, wx, wy) || (wx == px && wy == py)) return false;
    int32_t ok = cpu_.callFunction(syms_.CHAR_SearchPathAsLocation,
                                   {pAct, static_cast<uint32_t>(wx), static_cast<uint32_t>(wy)});
    if (ok == 0) return false;
    active_ = true; mode_ = DiabloMovementMode::WalkPoint;
    destX_ = wx; destY_ = wy; targetPtr_ = 0u;
    mapId_ = syms_.MAP_nID ? cpu_.readS32(syms_.MAP_nID) : -1;
    playerPtr_ = pAct; lastPlayerX_ = px; lastPlayerY_ = py; stuckTicks_ = 0;
    cornerSlideAttempted_ = false; resumeDestAfterSlide_ = false;
    return true;
}

void DiabloMovementController::tickMovementStep(const std::function<void()>& onTargetReached) {
    if (!active_) return;
    uint32_t pAct = getActivePlayerPtr();
    int32_t curMap = syms_.MAP_nID ? cpu_.readS32(syms_.MAP_nID) : -1;
    if (!isInGameplayField() || pAct == 0u || pAct != playerPtr_ ||
        curMap != mapId_ || !syms_.CHAR_MoveAsPath) {
        cancel();
        return;
    }

    int32_t moved = cpu_.callFunction(syms_.CHAR_MoveAsPath, {pAct});
    if (tryTriggerMapLink(pAct, 0, 0)) {
        cancel();
        return;
    }
    int16_t px = cpu_.readS16(pAct + 2u);
    int16_t py = cpu_.readS16(pAct + 4u);
    if (px == lastPlayerX_ && py == lastPlayerY_) {
        stuckTicks_++;
    } else {
        stuckTicks_ = 0;
        lastPlayerX_ = px;
        lastPlayerY_ = py;
        advanceWalkAnimFrame(pAct);
    }

    if (mode_ == DiabloMovementMode::WalkPoint && stuckTicks_ == 3 && !cornerSlideAttempted_ && syms_.CHAR_SearchPathAsLocation) {
        cornerSlideAttempted_ = true;
        int32_t dx = destX_ - px;
        int32_t dy = destY_ - py;
        int32_t sx = dx >= 0 ? 1 : -1;
        int32_t sy = dy >= 0 ? 1 : -1;
        int32_t candidates[4][2];
        if (std::abs(dx) >= std::abs(dy)) {
            candidates[0][0] = 16 * sx; candidates[0][1] = 16;
            candidates[1][0] = 16 * sx; candidates[1][1] = -16;
            candidates[2][0] = 0;       candidates[2][1] = 16;
            candidates[3][0] = 0;       candidates[3][1] = -16;
        } else {
            candidates[0][0] = 16;  candidates[0][1] = 16 * sy;
            candidates[1][0] = -16; candidates[1][1] = 16 * sy;
            candidates[2][0] = 16;  candidates[2][1] = 0;
            candidates[3][0] = -16; candidates[3][1] = 0;
        }
        auto [wPx, hPx] = getMapBoundsPx();
        int32_t maxW = std::max(8, wPx - 8);
        int32_t maxH = std::max(8, hPx - 8);
        for (const auto& cnd : candidates) {
            int32_t cx = std::clamp<int32_t>(px + cnd[0], 8, maxW);
            int32_t cy = std::clamp<int32_t>(py + cnd[1], 8, maxH);
            if (!isBlocking(cx, cy)) {
                if (cpu_.callFunction(syms_.CHAR_SearchPathAsLocation,
                                      {pAct, static_cast<uint32_t>(cx), static_cast<uint32_t>(cy)}) != 0) {
                    stuckTicks_ = 0;
                    resumeDestAfterSlide_ = true;
                    return;
                }
            }
        }
    }

    if (moved == 0 && resumeDestAfterSlide_ && mode_ == DiabloMovementMode::WalkPoint && syms_.CHAR_SearchPathAsLocation) {
        resumeDestAfterSlide_ = false;
        if (cpu_.callFunction(syms_.CHAR_SearchPathAsLocation,
                              {pAct, static_cast<uint32_t>(destX_), static_cast<uint32_t>(destY_)}) != 0) {
            return;
        }
    }

    if (moved == 0 || stuckTicks_ >= 6) {
        bool wasChase = (mode_ == DiabloMovementMode::ChaseTarget);
        cancel();
        if (wasChase && moved == 0 && onTargetReached) {
            onTargetReached();
        }
    }
}

void DiabloMovementController::cancel() {
    uint32_t pAct = getActivePlayerPtr();
    if (pAct != 0u && syms_.CHAR_RemovePath) {
        cpu_.callFunction(syms_.CHAR_RemovePath, {pAct});
    }
    resetWalkAnimToIdle(pAct);
    resetState();
}

void DiabloMovementController::resetState() {
    if (heldNativeDir_ >= 0 && syms_.handleCletEvent_Key && syms_.KEYSET_nData) {
        uint32_t k = cpu_.readU32(syms_.KEYSET_nData + static_cast<uint32_t>(heldNativeDir_) * 4u);
        cpu_.callFunction(syms_.handleCletEvent_Key, {3u, k});
    }
    active_ = false;
    mode_ = DiabloMovementMode::Idle;
    targetPtr_ = 0u;
    stuckTicks_ = 0;
    cornerSlideAttempted_ = false;
    resumeDestAfterSlide_ = false;
    heldDx_ = 0;
    heldDy_ = 0;
    heldNativeDir_ = -1;
    wasWalking_ = false;
    walkFrame_ = 0u;
}

DiabloMovementState DiabloMovementController::getState() const {
    uint32_t pAct = getActivePlayerPtr();
    return DiabloMovementState{
        active_,
        mode_,
        destX_,
        destY_,
        pAct ? static_cast<int32_t>(cpu_.readS16(pAct + 2u)) : 0,
        pAct ? static_cast<int32_t>(cpu_.readS16(pAct + 4u)) : 0,
        targetPtr_
    };
}

// === Inotia3GameHooks ===

Inotia3GameHooks::Inotia3GameHooks(ArmCpu& cpu, LibcHle& libc, const LoadedElf& elf, const GameHookOptions& opts)
    : nativeLayout(cpu, elf, opts.nativeLayoutPreset),
      diabloMovement(cpu, elf),
      cpu_(cpu),
      libc_(libc),
      elf_(elf),
      nativeHudVisibility_(opts.nativeHudVisibility),
      targetLogicFps_(opts.targetLogicFps),
      skipHubPopup_(opts.skipHubPopup),
      declutterOnlineMenu_(opts.declutterOnlineMenu),
      enableSaveBackups_(opts.enableSaveBackups),
      onDiabloTargetReached_(opts.onDiabloTargetReached) {
    resolveSymbols();
    installAllHooks();
}

uint32_t Inotia3GameHooks::sym(const std::string& name) const {
    auto it = syms_.find(name);
    if (it != syms_.end()) return it->second;
    auto eit = elf_.exportsByName.find(name);
    return (eit != elf_.exportsByName.end()) ? eit->second : 0u;
}

void Inotia3GameHooks::setTargetLogicFps(int fps) {
    targetLogicFps_ = fps;
    uint32_t timerPtr = sym("APPINFO_nTimer");
    if (timerPtr && fps > 0) {
        if (cpu_.readU16(timerPtr) != SAVE_BACKUP_TIMER_SENTINEL) {
            uint16_t desiredMs = static_cast<uint16_t>(std::max(16, static_cast<int>(std::lround(1000.0 / fps))));
            cpu_.writeU16(timerPtr, desiredMs);
        }
    }
}

void Inotia3GameHooks::resolveSymbols() {
    static const char* kNames[] = {
        "STATE_EnterHub", "STATE_Set", "HUBINSTALL_Save",
        "UICONTROLLIST_Add", "MAINMENU_DrawTapjoy", "MAINMENU_DrawHubIcon",
        "MAINMENU_DrawMercury", "MAINMENU_DrawMoreGames", "MAINMENU_DrawTermsOfUse",
        "Config_DrawHubLogout",
        "TouchUIView_InitMenu", "onCPI",
        "VP_DrawObj", "VP_DrawObjectAni_Normal", "VP_DrawObjectRepeat",
        "VP_DrawObj_Skill", "VP_DrawObjectAni_Pad", "VP_DrawObjectBack_Pad",
        "VP_DrawObjectAni_Pad_Fire", "VP_DrawObjectBack_PadFire", "VP_DrawObjectBack_Nenu",
        "VP_DrawObjectBack_Char", "VP_DrawObj_Map", "VP_DrawObjectBack_Map",
        "VP_Create", "VP_Draw", "LoadEnvInfoVPad",
        "VP_TouchObject_Skill", "VP_TouchObject_Pad_Fire", "VP_TouchObject_Menu",
        "VP_TouchObject_Map", "VP_TouchObject_Char",
        "PLAYER_ShortcutBar", "PLAYER_nShortcutIndex", "PLAYER_pActivePlayer",
        "PLAYER_PutShortcut", "CHAR_FindAction",
        "PARTY_nSize", "PARTY_nMenuIndex", "PARTY_pChar", "PARTY_SetActivePlayer", "PARTY_SetNextActivePlayerAnyway",
        "Party_state", "TouchUIView_bAIConfig", "questList",
        "MIXSYSTEM_pRecipeBox", "UI_ItemDivideIsOn",
        "CHAR_GetName", "CHAR_GetStat", "CHAR_GetAttr",
        "MainProcess", "APPINFO_nTimer",
        "HubSave_GetFolderName", "HubSave_MoveFile", "SAVE_SaveDataAsNameAndKey", "CS_fsRemove",
        "UI_listControl", "STATE_nState", "GAMESTATE_nState", "MAP_nID",
        "MAP_nW", "MAP_nH", "MAP_nFocusX", "MAP_nFocusY",
        "POPUPMSG_bOn", "POPUPMSG_nType", "POPUPMSG_nIndex", "popup",
        "NPCPopup", "isChoicePopupActive", "WipeOutPopup",
        "choiceButton", "CHOICE_nItemCount", "CHOICE_nFocusIndex",
        "g_popUpButton", "NPCTASKLIST_nCount", "NPCTASKLIST_nIndex", "EVTSYSTEM_PressKey",
        "IsIfreeEvent", "KEYSET_nData", "POPUPMSG_PressKey",
        "GAMESTATE_fpPressKey", "KEY_nCode", "KEY_bPressed",
        "TouchUIView_getState", "TouchUIView_InitSkillEquip", "TouchUIView_TerminateSkillEquip",
        "TouchUIView_DrawSkillEquip", "TouchUIView_InitSystemSettingCustomize",
        "TouchUIView_TerminateSystemSettingCustomize", "g_uiView",
        "systemList", "settingList",
        "g_nGlobalCoolTimeCount", "SHORTCUT_GetState", "CHAR_GetActionCoolTime",
        "CHECKTIME_nPotionTick", "CHECKTIME_nBuffItemTick", "CHECKTIME_nSiegeItemTick",
        "CHECKTIME_nFreeWillTick"
    };
    for (const char* name : kNames) {
        auto it = elf_.exportsByName.find(name);
        if (it != elf_.exportsByName.end()) syms_[name] = it->second;
    }

    hot_.STATE_nState = sym("STATE_nState");
    hot_.GAMESTATE_nState = sym("GAMESTATE_nState");
    hot_.MAP_nID = sym("MAP_nID");
    hot_.POPUPMSG_bOn = sym("POPUPMSG_bOn");
    hot_.POPUPMSG_nType = sym("POPUPMSG_nType");
    hot_.POPUPMSG_nIndex = sym("POPUPMSG_nIndex");
    hot_.popup = sym("popup");
    hot_.NPCPopup = sym("NPCPopup");
    hot_.WipeOutPopup = sym("WipeOutPopup");
    hot_.isChoicePopupActive = sym("isChoicePopupActive");
    hot_.choiceButton = sym("choiceButton");
    hot_.CHOICE_nItemCount = sym("CHOICE_nItemCount");
    hot_.CHOICE_nFocusIndex = sym("CHOICE_nFocusIndex");
    hot_.g_popUpButton = sym("g_popUpButton");
    hot_.NPCTASKLIST_nCount = sym("NPCTASKLIST_nCount");
    hot_.NPCTASKLIST_nIndex = sym("NPCTASKLIST_nIndex");
    hot_.PARTY_nSize = sym("PARTY_nSize");
    hot_.PARTY_nMenuIndex = sym("PARTY_nMenuIndex");
    hot_.PARTY_pChar = sym("PARTY_pChar");
    hot_.Party_state = sym("Party_state");
    hot_.TouchUIView_bAIConfig = sym("TouchUIView_bAIConfig");
    hot_.questList = sym("questList");
    hot_.MIXSYSTEM_pRecipeBox = sym("MIXSYSTEM_pRecipeBox");
    hot_.UI_ItemDivideIsOn = sym("UI_ItemDivideIsOn");
    hot_.IsIfreeEvent = sym("IsIfreeEvent");
    hot_.UI_listControl = sym("UI_listControl");
    hot_.PLAYER_nShortcutIndex = sym("PLAYER_nShortcutIndex");
    hot_.PLAYER_ShortcutBar = sym("PLAYER_ShortcutBar");
    hot_.g_uiView = sym("g_uiView");
    hot_.systemList = sym("systemList");
    hot_.settingList = sym("settingList");
    hot_.KEYSET_nData = sym("KEYSET_nData");
    hot_.POPUPMSG_PressKey = sym("POPUPMSG_PressKey");
    hot_.GAMESTATE_fpPressKey = sym("GAMESTATE_fpPressKey");
    hot_.KEY_nCode = sym("KEY_nCode");
    hot_.KEY_bPressed = sym("KEY_bPressed");
    hot_.EVTSYSTEM_PressKey = sym("EVTSYSTEM_PressKey");

    for (const char* bn : {
             "MAINMENU_DrawTapjoy", "MAINMENU_DrawHubIcon",
             "MAINMENU_DrawMercury", "MAINMENU_DrawMoreGames", "MAINMENU_DrawTermsOfUse",
             "Config_DrawHubLogout"}) {
        uint32_t addr = sym(bn);
        if (addr) blockedDrawCallbacks_.insert(addr & ~1u);
    }
}

void Inotia3GameHooks::installAllHooks() {
    uint32_t enterHub = sym("STATE_EnterHub");
    uint32_t stateSet = sym("STATE_Set");
    uint32_t hubSave = sym("HUBINSTALL_Save");
    if (enterHub && stateSet && hubSave) {
        cpu_.registerTrap(enterHub, "HOOK:STATE_EnterHub", [this, enterHub, stateSet, hubSave](ArmCpu& c) {
            if (!skipHubPopup_) {
                c.callOriginal(enterHub);
                return;
            }
            c.callFunction(stateSet, {5u});
            c.callFunction(hubSave, {0u});
        });
        installedHooks_.push_back("STATE_EnterHub");
    }

    uint32_t uiAdd = sym("UICONTROLLIST_Add");
    if (uiAdd && !blockedDrawCallbacks_.empty()) {
        cpu_.registerTrap(uiAdd, "HOOK:UICONTROLLIST_Add", [this, uiAdd](ArmCpu& c) {
            uint32_t listPtr = c.r[0], ctrlPtr = c.r[1];
            if (declutterOnlineMenu_ && ctrlPtr != 0u) {
                uint32_t drawCb = c.readU32(ctrlPtr + UICTRL_OFF_DRAW_CB) & ~1u;
                if (blockedDrawCallbacks_.count(drawCb) > 0) {
                    c.r[0] = 1u;
                    return;
                }
            }
            c.r[0] = static_cast<uint32_t>(c.callOriginal(uiAdd, {listPtr, ctrlPtr}));
        });
        installedHooks_.push_back("UICONTROLLIST_Add");
    }

    uint32_t initMenu = sym("TouchUIView_InitMenu");
    uint32_t onCpiAddr = sym("onCPI");
    if (initMenu && onCpiAddr) {
        cpu_.registerTrap(initMenu, "HOOK:TouchUIView_InitMenu", [this, initMenu, onCpiAddr](ArmCpu& c) {
            c.callOriginal(initMenu);
            if (declutterOnlineMenu_) c.writeU8(onCpiAddr, 0u);
        });
        installedHooks_.push_back("TouchUIView_InitMenu");
    }

    uint32_t vpCreate = sym("VP_Create");
    if (vpCreate) {
        cpu_.registerTrap(vpCreate, "HOOK:VP_Create", [this, vpCreate](ArmCpu& c) {
            c.callOriginal(vpCreate, {c.r[0], c.r[1], c.r[2], c.r[3]});
            vpLayoutPendingCapture_ = true;
        });
        installedHooks_.push_back("VP_Create");
    }

    uint32_t loadEnvVpad = sym("LoadEnvInfoVPad");
    if (loadEnvVpad) {
        cpu_.registerTrap(loadEnvVpad, "HOOK:LoadEnvInfoVPad", [this, loadEnvVpad](ArmCpu& c) {
            c.callOriginal(loadEnvVpad);
            vpLayoutPendingCapture_ = true;
        });
        installedHooks_.push_back("LoadEnvInfoVPad");
    }

    uint32_t vpDraw = sym("VP_Draw");
    if (vpDraw) {
        cpu_.registerTrap(vpDraw, "HOOK:VP_Draw", [this, vpDraw](ArmCpu& c) {
            if (vpLayoutPendingCapture_) {
                vpLayoutPendingCapture_ = false;
                nativeLayout.captureOriginalSlots();
                if (isInSkillEquipMode()) {
                    nativeLayout.applySkillEquipLayout(inCustomizeHook_);
                } else {
                    nativeLayout.applyActiveLayout();
                }
            }
            if (!isInSkillEquipMode() &&
                nativeLayout.preset() == NativeLayoutPreset::RgdsClean &&
                nativeHudVisibility_ == NativeHudVisibility::HideAll) {
                return;
            }
            c.callOriginal(vpDraw);
        });
        installedHooks_.push_back("VP_Draw");
    }

    uint32_t initSkillEquip = sym("TouchUIView_InitSkillEquip");
    if (initSkillEquip) {
        cpu_.registerTrap(initSkillEquip, "HOOK:TouchUIView_InitSkillEquip", [this, initSkillEquip](ArmCpu& c) {
            c.callOriginal(initSkillEquip, {c.r[0], c.r[1], c.r[2]});
            inSkillEquipHook_ = true;
            nativeLayout.applySkillEquipLayout(false);
        });
        installedHooks_.push_back("TouchUIView_InitSkillEquip");
    }

    uint32_t termSkillEquip = sym("TouchUIView_TerminateSkillEquip");
    if (termSkillEquip) {
        cpu_.registerTrap(termSkillEquip, "HOOK:TouchUIView_TerminateSkillEquip", [this, termSkillEquip](ArmCpu& c) {
            c.callOriginal(termSkillEquip);
            inSkillEquipHook_ = false;
            nativeLayout.applyActiveLayout();
        });
        installedHooks_.push_back("TouchUIView_TerminateSkillEquip");
    }

    uint32_t initCustomize = sym("TouchUIView_InitSystemSettingCustomize");
    if (initCustomize) {
        cpu_.registerTrap(initCustomize, "HOOK:TouchUIView_InitSystemSettingCustomize", [this, initCustomize](ArmCpu& c) {
            c.callOriginal(initCustomize);
            inCustomizeHook_ = true;
            nativeLayout.applySkillEquipLayout(true);
        });
        installedHooks_.push_back("TouchUIView_InitSystemSettingCustomize");
    }

    uint32_t termCustomize = sym("TouchUIView_TerminateSystemSettingCustomize");
    if (termCustomize) {
        cpu_.registerTrap(termCustomize, "HOOK:TouchUIView_TerminateSystemSettingCustomize", [this, termCustomize](ArmCpu& c) {
            c.callOriginal(termCustomize);
            inCustomizeHook_ = false;
            nativeLayout.applyActiveLayout();
        });
        installedHooks_.push_back("TouchUIView_TerminateSystemSettingCustomize");
    }

    for (const char* vpName : {
             "VP_DrawObj", "VP_DrawObjectAni_Normal", "VP_DrawObjectRepeat",
             "VP_DrawObj_Skill", "VP_DrawObjectAni_Pad", "VP_DrawObjectBack_Pad",
             "VP_DrawObjectAni_Pad_Fire", "VP_DrawObjectBack_PadFire", "VP_DrawObjectBack_Nenu",
             "VP_DrawObjectBack_Char", "VP_DrawObj_Map", "VP_DrawObjectBack_Map"}) {
        uint32_t addr = sym(vpName);
        if (!addr) continue;
        cpu_.registerTrap(addr, std::string("HOOK:") + vpName, [this, addr](ArmCpu& c) {
            int32_t idx = static_cast<int32_t>(c.r[0]);
            if (shouldSuppressVpSlot(idx)) return;
            c.callOriginal(addr, {c.r[0]});
        });
        installedHooks_.push_back(vpName);
    }

    uint32_t mainProc = sym("MainProcess");
    uint32_t timerPtr = sym("APPINFO_nTimer");
    if (mainProc && timerPtr) {
        cpu_.registerTrap(mainProc, "HOOK:MainProcess", [this, mainProc, timerPtr](ArmCpu& c) {
            uint32_t p1 = c.r[0], p2 = c.r[1];
            uint16_t curTimer = c.readU16(timerPtr);
            if (curTimer != SAVE_BACKUP_TIMER_SENTINEL && targetLogicFps_ > 0) {
                uint16_t desiredMs = static_cast<uint16_t>(std::max(16, static_cast<int>(std::lround(1000.0 / targetLogicFps_))));
                c.writeU16(timerPtr, desiredMs);
            }
            if (diabloMovement.hasHeldDirection()) {
                diabloMovement.syncNativeHeldKeyBeforeTick();
            } else {
                diabloMovement.tickMovementStep(onDiabloTargetReached_);
            }
            c.callOriginal(mainProc, {p1, p2});
            if (vpLayoutPendingCapture_) {
                vpLayoutPendingCapture_ = false;
                nativeLayout.captureOriginalSlots();
                if (isInSkillEquipMode()) {
                    nativeLayout.applySkillEquipLayout(inCustomizeHook_);
                } else {
                    nativeLayout.applyActiveLayout();
                }
            }
        });
        installedHooks_.push_back("MainProcess");
    }

    uint32_t hubFolder = sym("HubSave_GetFolderName");
    if (hubFolder) {
        cpu_.registerTrap(hubFolder, "HOOK:HubSave_GetFolderName", [](ArmCpu& c) {
            uint32_t outPtr = c.r[1];
            int32_t outSize = static_cast<int32_t>(c.r[2]);
            if (outPtr != 0u && outSize > 0) c.writeU8(outPtr, 0u);
        });
        installedHooks_.push_back("HubSave_GetFolderName");
    }

    uint32_t hubMove = sym("HubSave_MoveFile");
    if (hubMove) {
        cpu_.registerTrap(hubMove, "NOOP:HubSave_MoveFile", [](ArmCpu& c) { c.r[0] = 0u; });
        installedHooks_.push_back("HubSave_MoveFile");
    }

    uint32_t saveAs = sym("SAVE_SaveDataAsNameAndKey");
    if (saveAs) {
        cpu_.registerTrap(saveAs, "HOOK:SAVE_SaveDataAsNameAndKey", [this, saveAs](ArmCpu& c) {
            uint32_t namePtr = c.r[0], dataPtr = c.r[1], len = c.r[2], keyPtr = c.r[3];
            if (enableSaveBackups_ && namePtr != 0u) {
                std::string name = c.readCString(namePtr);
                if (isSaveSlotFilename(name)) libc_.backupVfsFile(name, ".bak", false);
            }
            c.r[0] = static_cast<uint32_t>(c.callOriginal(saveAs, {namePtr, dataPtr, len, keyPtr}));
        });
        installedHooks_.push_back("SAVE_SaveDataAsNameAndKey");
    }

    uint32_t fsRemove = sym("CS_fsRemove");
    if (fsRemove) {
        cpu_.registerTrap(fsRemove, "HOOK:CS_fsRemove", [this, fsRemove](ArmCpu& c) {
            uint32_t namePtr = c.r[0];
            int32_t type = static_cast<int32_t>(c.r[1]);
            if (enableSaveBackups_ && type == 1 && namePtr != 0u) {
                std::string name = c.readCString(namePtr);
                if (isSaveSlotFilename(name) && libc_.backupVfsFile(name, ".del", true)) return;
            }
            c.callOriginal(fsRemove, {namePtr, static_cast<uint32_t>(type)});
        });
        installedHooks_.push_back("CS_fsRemove");
    }

    if (declutterOnlineMenu_) {
        static const char* kOnlineNoopSyms[] = {
            // MainMenu & Config online/ad handlers
            "MAINMENU_EventTapjoy", "MAINMENU_EventHubIcon", "MAINMENU_EventMercury",
            "MAINMENU_EventMoreGames", "MAINMENU_EventTermsOfUse", "Config_EventHubLogout",
            "TapjoyCallbackMsg",
            // Ads / Mercury / Offerwall / UpdateNotice / Review / MoreGames
            "CS_MercuryShowEx", "CS_MercuryShowForEvent", "CS_MercuryShowForNotice",
            "CS_MercuryForcedShowForEvent", "CS_MercuryForcedShowForNotice",
            "CS_MercuryShowMoregamesPopup", "CS_MercuryShowReviewPopup",
            "CS_MercuryGetBadge", "CS_MercuryGetBadgeType",
            "CS_OfferwallShow", "CS_OfferwallShowEx", "CS_OfferwallGetState",
            "CS_OfferwallRewardFinish", "CS_UpdateNoticeShowPopup", "CS_UpdateNoticeGetPopupInfo",
            "CallReview", "ConfirmReview", "IsReviewEnabled",
            "GotoReview", "GotoShowMoreGames", "GoToUpdataFullVersion",
            // Cash Shop / Gem Store / IAP / Billing
            "GoToAdventureShop", "GoToGemStore", "SystemMenuAdventureShop_GoToTheGemStore",
            "WIPEOUT_GoToTheAdventureShop", "CS_IapStoreStart", "CS_IapStoreEnd",
            "CS_IapBuyItem", "CS_IapBuyFinish", "CS_IapRestoreItem",
            "CS_IapRequestBalance", "CS_IapAuthorizeLicense",
            "INVENMENU_SendNetworkLog", "Network_SetGEMStoreLog",
            // Com2uS Hub Online / Social / Cloud
            "C2S_HubAutoLogin", "C2S_HubMain", "C2S_HubAlertPopup",
            "C2SHubSaveDataCheckExistFromServer", "onHubAuth", "onHubShow",
            "onHubMoreGames", "onHubLogout", "onHubFacebookSendInvitation",
            "onHubFacebookSendMessage", "onHubFacebookShareActivity", "onHubGooglePlusShareActivity",
            // Flurry Analytics & Raw Network
            "jFlurryStart", "jFlurryEnd", "jFlurrySend", "jFlurrySetAge",
            "jFlurrySetGender", "Extend_FlurryStart",
            "Network_Connect", "Network_SendData", "Network_IsConnected",
            "jIsUsableNetwork", "jGetActiveNetwork", "CS_netGetActiveNetwork",
        };
        for (const char* name : kOnlineNoopSyms) {
            uint32_t addr = sym(name);
            if (!addr) continue;
            cpu_.registerTrap(addr, std::string("NOOP:") + name, [](ArmCpu& c) { c.r[0] = 0u; });
            installedHooks_.push_back(name);
        }
    }
}

bool Inotia3GameHooks::isInSkillEquipMode() const {
    if (inSkillEquipHook_ || inCustomizeHook_) return true;
    if (hot_.g_uiView) {
        // TouchUIView_SetState enum @ 0x0c6fde: 4=Party, 9=Customize, 10=AdventureShop, 12=SkillEquip.
        int32_t uiState = cpu_.readS32(hot_.g_uiView);
        if (uiState == 12 || uiState == 9) return true;
    }
    return false;
}

void Inotia3GameHooks::syncSkillEquipLayoutAfterLoad() {
    int32_t uiState = hot_.g_uiView ? cpu_.readS32(hot_.g_uiView) : -1;
    inSkillEquipHook_ = (uiState == 12);
    inCustomizeHook_ = (uiState == 9);
    if (inSkillEquipHook_ || inCustomizeHook_) {
        nativeLayout.applySkillEquipLayout(inCustomizeHook_);
    } else {
        nativeLayout.applyActiveLayout();
    }
}

bool Inotia3GameHooks::shouldSuppressVpSlot(int idx) const {
    if (isInSkillEquipMode()) {
        if (inCustomizeHook_) return false;
        return !(idx >= 3 && idx <= 8);
    }
    if (nativeLayout.isSlotHidden(idx)) return true;
    if (nativeHudVisibility_ == NativeHudVisibility::ShowNative) return false;
    if (idx == 2 || (idx >= 9 && idx <= 11)) return false;

    if (idx >= 3 && idx <= 8) {
        if (nativeHudVisibility_ == NativeHudVisibility::HideAll) return true;
        if (!hot_.PLAYER_ShortcutBar || !hot_.PLAYER_nShortcutIndex) return false;
        int pageBase = static_cast<int>(cpu_.readU8(hot_.PLAYER_nShortcutIndex));
        int entryIdx = pageBase - 3 + idx;
        if (entryIdx >= 0 && entryIdx < SHORTCUT_BAR_SLOTS) {
            return cpu_.readU8(hot_.PLAYER_ShortcutBar + static_cast<uint32_t>(entryIdx) * SHORTCUT_ENTRY_BYTES) == 0u;
        }
        return true;
    }

    return idx == 1 || idx == 0x0c || idx == 0x0d || idx == 0x0e;
}

GameUiSnapshot Inotia3GameHooks::readGameUiSnapshot() const {
    GameUiSnapshot out;
    out.state = hot_.STATE_nState ? cpu_.readS16(hot_.STATE_nState) : 0;
    out.gameState = hot_.GAMESTATE_nState ? cpu_.readS32(hot_.GAMESTATE_nState) : 0;
    out.uiViewState = hot_.g_uiView ? cpu_.readS32(hot_.g_uiView) : 0;
    out.mapId = hot_.MAP_nID ? cpu_.readS32(hot_.MAP_nID) : -1;
    out.partySize = hot_.PARTY_nSize ? static_cast<uint8_t>(std::min<uint32_t>(cpu_.readU8(hot_.PARTY_nSize), 3u)) : 0u;
    out.menuCharIndex = hot_.PARTY_nMenuIndex ? cpu_.readU8(hot_.PARTY_nMenuIndex) : 0u;

    out.msgPopupActive = (hot_.POPUPMSG_bOn && cpu_.readU8(hot_.POPUPMSG_bOn) != 0);
    out.npcPopupActive = (hot_.NPCPopup && cpu_.readU8(hot_.NPCPopup) != 0) ||
                         (out.state == 7 && (out.gameState == 14 || out.gameState == 15));
    out.choicePopupActive = (hot_.isChoicePopupActive && cpu_.readU8(hot_.isChoicePopupActive) != 0);
    const bool wipeOutActive = (hot_.WipeOutPopup && cpu_.readU8(hot_.WipeOutPopup) != 0);
    out.hasNpcTaskList = (hot_.NPCTASKLIST_nCount && cpu_.readU8(hot_.NPCTASKLIST_nCount) > 0);
    out.popupActive = out.msgPopupActive || out.npcPopupActive || out.choicePopupActive || wipeOutActive;

    out.isIfreeEvent = hot_.IsIfreeEvent ? ((cpu_.callFunction(hot_.IsIfreeEvent) & 0xff) != 0) : true;

    if (hot_.UI_listControl) {
        int32_t count = std::clamp(cpu_.readS32(hot_.UI_listControl + UICTRL_LIST_OFF_COUNT), 0, 64);
        uint32_t entriesPtr = cpu_.readU32(hot_.UI_listControl + UICTRL_LIST_OFF_ENTRIES);
        if (entriesPtr != 0u && count > 0) {
            for (int32_t i = 0; i < count; ++i) {
                uint32_t base = entriesPtr + static_cast<uint32_t>(i) * UICTRL_ENTRY_STRIDE;
                out.widgets.push_back(UiControlWidget{
                    i,
                    cpu_.readS32(base + UICTRL_OFF_CENTER_X),
                    cpu_.readS32(base + UICTRL_OFF_CENTER_Y),
                    cpu_.readS32(base + UICTRL_OFF_WIDTH),
                    cpu_.readS32(base + UICTRL_OFF_HEIGHT),
                    cpu_.readU32(base + UICTRL_OFF_CLICK_CB) != 0u
                });
            }
        }
    }

    out.shortcutPageIndex = hot_.PLAYER_nShortcutIndex ? cpu_.readU8(hot_.PLAYER_nShortcutIndex) : 0u;
    out.shortcutOccupied.reserve(6);
    for (int i = 0; i < 6; ++i) {
        if (!hot_.PLAYER_ShortcutBar) {
            out.shortcutOccupied.push_back(false);
        } else {
            uint32_t entryIdx = (static_cast<uint32_t>(out.shortcutPageIndex) + static_cast<uint32_t>(i)) % SHORTCUT_BAR_SLOTS;
            out.shortcutOccupied.push_back(cpu_.readU8(hot_.PLAYER_ShortcutBar + entryIdx * SHORTCUT_ENTRY_BYTES) != 0u);
        }
    }

    out.inSkillEquip = isInSkillEquipMode();
    out.inGameplayField = (out.state == 7 && out.gameState == 2 && !out.popupActive && !out.inSkillEquip);
    const bool inPauseMenu = (out.state == 7) && ((out.gameState >= 3 && out.gameState <= 12) || out.inSkillEquip);
    const bool inStore = (out.state == 7 && out.gameState == 16);
    const bool inMixture = (out.state == 7 && out.gameState == 31);
    const bool inStoreOrMixture = inStore || inMixture;
    out.inDialogEvent = (out.state == 7 && !out.inGameplayField && !inPauseMenu && !inStoreOrMixture &&
                         !out.popupActive && !out.isIfreeEvent);

    bool itemDivideActive = false;
    if (!out.inGameplayField && hot_.UI_ItemDivideIsOn) {
        uint32_t flagPtr = cpu_.readU32(elf_.base + 0x1414f4u);
        if (flagPtr >= 0x1000u && flagPtr < GUEST_MEM_SIZE) {
            itemDivideActive = (cpu_.readU8(flagPtr) != 0u);
        } else {
            itemDivideActive = ((cpu_.callFunction(hot_.UI_ItemDivideIsOn) & 0xff) != 0);
        }
    }
    const bool mixBookActive = ((inMixture || (inPauseMenu && out.uiViewState == 2)) &&
                                hot_.MIXSYSTEM_pRecipeBox && cpu_.readU32(hot_.MIXSYSTEM_pRecipeBox) != 0u);
    const bool aiConfigActive = (inPauseMenu && out.uiViewState == 1 && hot_.TouchUIView_bAIConfig &&
                                 cpu_.readU8(hot_.TouchUIView_bAIConfig) != 0u);
    const uint32_t partySubState = hot_.Party_state ? cpu_.readU32(hot_.Party_state) : 0u;

    auto pushRectXYXY = [&](uint32_t addr) -> bool {
        if (!addr) return false;
        int32_t x1 = cpu_.readS32(addr + 0u);
        int32_t y1 = cpu_.readS32(addr + 4u);
        int32_t x2 = cpu_.readS32(addr + 8u);
        int32_t y2 = cpu_.readS32(addr + 12u);
        int32_t w = x2 - x1;
        int32_t h = y2 - y1;
        if (w >= 8 && h >= 8 && x1 >= 0 && x2 <= GUEST_SCREEN_W && y1 >= 0 && y2 <= GUEST_SCREEN_H) {
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                x1 + w / 2,
                y1 + h / 2,
                w,
                h,
                true
            });
            return true;
        }
        return false;
    };

    auto pushRectXYWH = [&](uint32_t addr) -> bool {
        if (!addr) return false;
        int32_t x = cpu_.readS32(addr + 0u);
        int32_t y = cpu_.readS32(addr + 4u);
        int32_t w = cpu_.readS32(addr + 8u);
        int32_t h = cpu_.readS32(addr + 12u);
        if (w >= 8 && h >= 8 && x >= 0 && x + w <= GUEST_SCREEN_W && y >= 0 && y + h <= GUEST_SCREEN_H) {
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                x + w / 2,
                y + h / 2,
                w,
                h,
                true
            });
            return true;
        }
        return false;
    };

    auto pushTakePosRect = [&](uint32_t rectAddr, int npcTaskRow = -1, bool clipQuestList = false) {
        if (!rectAddr) return;
        int32_t left = cpu_.readS32(rectAddr + 0u);
        int32_t right = cpu_.readS32(rectAddr + 4u);
        int32_t top = cpu_.readS32(rectAddr + 8u);
        int32_t bottom = cpu_.readS32(rectAddr + 12u);
        int32_t w = cpu_.readS32(rectAddr + 16u);
        int32_t h = cpu_.readS32(rectAddr + 20u);
        if (w <= 0) w = right - left;
        if (h <= 0) h = bottom - top;
        if (clipQuestList && (top < 45 || top + h > 255)) return;
        if (w >= 8 && h >= 8 && left >= 0 && left + w <= GUEST_SCREEN_W && top >= 0 && top + h <= GUEST_SCREEN_H) {
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                left + w / 2,
                top + h / 2,
                w,
                h,
                true,
                npcTaskRow
            });
        }
    };

    auto pushButtonVisualRect = [&](uint32_t btnAddr) {
        if (!btnAddr) return;
        int32_t bx = cpu_.readS32(btnAddr + 0u);
        int32_t by = cpu_.readS32(btnAddr + 4u);
        uint32_t locPtr = cpu_.readU32(btnAddr + 8u);
        if (locPtr >= 0x1000u && locPtr + 16u <= GUEST_MEM_SIZE) {
            int32_t bw = cpu_.readS32(locPtr + 8u);
            int32_t bh = cpu_.readS32(locPtr + 12u);
            if (bw >= 8 && bh >= 8 && bx >= 0 && bx + bw <= GUEST_SCREEN_W && by >= 0 && by + bh <= GUEST_SCREEN_H) {
                out.widgets.push_back(UiControlWidget{
                    static_cast<int>(out.widgets.size()),
                    bx + bw / 2,
                    by + bh / 2,
                    bw,
                    bh,
                    true
                });
                return;
            }
        }
        pushTakePosRect(btnAddr + 12u);
    };

    auto pushNodeList = [&](uint32_t listSym, bool clipQuestList) {
        if (!listSym) return;
        uint32_t head = cpu_.readU32(listSym + 0x20u);
        int safety = 0;
        for (uint32_t n = head; n >= 0x1000u && n + 0x30u <= GUEST_MEM_SIZE && safety < 24;
             n = cpu_.readU32(n + 0x2cu), ++safety) {
            pushTakePosRect(n + 0x4u, -1, clipQuestList);
        }
    };

    auto pushPortraitTabs = [&]() {
        const uint32_t base = elf_.base + 0x15a128u;
        const int count = std::clamp<int>(out.partySize, 1, 3);
        for (int i = 0; i < count; ++i) {
            pushRectXYXY(base + static_cast<uint32_t>(i) * 16u);
        }
    };

    auto pushMenuBottomTabs = [&]() {
        const uint32_t base = elf_.base + 0x159b28u;
        int added = 0;
        for (int i = 0; i < 7; ++i) {
            if (pushRectXYXY(base + static_cast<uint32_t>(i) * 16u)) {
                ++added;
            }
        }
        if (added == 0) {
            static constexpr int kTabX[6] = {61, 132, 203, 275, 347, 418};
            static constexpr int kTabW[6] = {48, 39, 37, 43, 42, 54};
            for (int t = 0; t < 6; ++t) {
                out.widgets.push_back(UiControlWidget{
                    static_cast<int>(out.widgets.size()),
                    kTabX[t], 283, kTabW[t], 20, true
                });
            }
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                22, 159, 45, 45, true
            });
        }
    };

    std::vector<UiControlWidget> popBtns;
    if (!out.inGameplayField && hot_.g_popUpButton) {
        for (int i = 0; i < 5; ++i) {
            uint32_t b = hot_.g_popUpButton + static_cast<uint32_t>(i) * 24u;
            int32_t x = cpu_.readS32(b + 0u);
            int32_t y = cpu_.readS32(b + 4u);
            int32_t w = cpu_.readS32(b + 8u);
            int32_t h = cpu_.readS32(b + 12u);
            int32_t st = cpu_.readS32(b + 16u);
            if (st != -1 && w >= 8 && h >= 8 && x >= 0 && x + w <= GUEST_SCREEN_W && y >= 0 && y + h <= GUEST_SCREEN_H) {
                popBtns.push_back(UiControlWidget{
                    static_cast<int>(popBtns.size()),
                    x + w / 2,
                    y + h / 2,
                    w,
                    h,
                    true
                });
            }
        }
    }

    if (itemDivideActive) {
        out.widgets.clear();
        const uint32_t base = elf_.base + 0x14bff4u;
        for (int i = 0; i < 4; ++i) {
            pushRectXYWH(base + static_cast<uint32_t>(i) * 16u);
        }
    } else if (out.msgPopupActive && hot_.popup) {
        out.widgets.clear();
        uint8_t ptype = hot_.POPUPMSG_nType ? cpu_.readU8(hot_.POPUPMSG_nType) : 0u;
        if (ptype == 1u) {
            pushButtonVisualRect(hot_.popup + 208u);
            pushButtonVisualRect(hot_.popup + 252u);
        } else {
            pushButtonVisualRect(hot_.popup + 120u);
        }
    } else if (out.choicePopupActive && hot_.choiceButton) {
        out.widgets.clear();
        int32_t cnt = hot_.CHOICE_nItemCount ? std::clamp<int32_t>(cpu_.readU8(hot_.CHOICE_nItemCount), 0, 4) : 0;
        for (int32_t i = 0; i < cnt; ++i) {
            pushButtonVisualRect(hot_.choiceButton + static_cast<uint32_t>(i) * 44u);
        }
    } else if (out.npcPopupActive && hot_.NPCPopup) {
        out.widgets.clear();
        if (hot_.NPCTASKLIST_nCount) {
            int taskCnt = std::clamp<int>(cpu_.readU8(hot_.NPCTASKLIST_nCount), 0, 5);
            for (int i = 0; i < taskCnt; ++i) {
                pushTakePosRect(hot_.NPCPopup + static_cast<uint32_t>(4 + i) * 44u + 132u, i);
            }
        }
        pushButtonVisualRect(hot_.NPCPopup + 120u);
        pushButtonVisualRect(hot_.NPCPopup + 164u);
    } else if (wipeOutActive && hot_.WipeOutPopup) {
        out.widgets.clear();
        pushButtonVisualRect(hot_.WipeOutPopup + 120u);
        pushButtonVisualRect(hot_.WipeOutPopup + 164u);
    } else if (mixBookActive) {
        out.widgets.clear();
        const uint32_t base = elf_.base + 0x1534b8u;
        for (int i = 0; i < 16; ++i) {
            pushRectXYXY(base + static_cast<uint32_t>(i) * 16u);
        }
    } else if (!popBtns.empty()) {
        out.widgets = std::move(popBtns);
    } else if (aiConfigActive && !out.widgets.empty()) {
        // Keep UI_listControl AI Config widgets when active
    } else if (inStore) {
        out.widgets.clear();
        const uint32_t base = elf_.base + 0x14ddfcu;
        for (int i = 0; i < 49; ++i) {
            pushRectXYXY(base + static_cast<uint32_t>(i) * 16u);
        }
    } else if (inMixture) {
        out.widgets.clear();
        const uint32_t base = elf_.base + 0x14da9cu;
        for (int i = 0; i < 28; ++i) {
            pushRectXYXY(base + static_cast<uint32_t>(i) * 16u);
        }
    } else if (inPauseMenu) {
        out.widgets.clear();
        auto pushUiViewButtons = [&](bool filterPartyState) {
            if (!hot_.g_uiView) return;
            int32_t btnCount = std::clamp(cpu_.readS32(hot_.g_uiView + 0x34u), 0, 64);
            uint32_t btnPtr = cpu_.readU32(hot_.g_uiView + 0x38u);
            if (btnPtr != 0u && btnCount > 0) {
                for (int32_t i = 0; i < btnCount; ++i) {
                    if (filterPartyState) {
                        bool allow = (i <= 16);
                        if (!allow) {
                            if (partySubState == 0u) allow = (i >= 17 && i <= 18);
                            else if (partySubState == 1u) allow = (i >= 27 && i <= 42);
                            else if (partySubState == 2u) allow = (i >= 19 && i <= 26);
                        }
                        if (!allow) continue;
                    }
                    pushRectXYXY(btnPtr + static_cast<uint32_t>(i) * 16u);
                }
            }
        };

        if (out.uiViewState == 12 || out.uiViewState == 9) {
            for (const auto& s : nativeLayout.getSlotRects()) {
                if (!s.visible) continue;
                if (out.uiViewState == 12 && !(s.slot >= 3 && s.slot <= 8)) continue;
                if (s.width >= 8 && s.height >= 8) {
                    out.widgets.push_back(UiControlWidget{
                        static_cast<int>(out.widgets.size()),
                        s.centerX, s.centerY, s.width, s.height, true
                    });
                }
            }
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                22, 159, 45, 45, true
            });
        } else if (out.uiViewState == 1) {
            // Status: AI SETTING button (x=40, y=210, w=120, h=40) + portrait tabs + bottom tabs
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                100, 230, 120, 40, true
            });
            pushUiViewButtons(false);
            pushPortraitTabs();
            pushMenuBottomTabs();
        } else if (out.uiViewState == 2 || out.uiViewState == 3) {
            // Equip / Skill: all slot/skill rects + portrait tabs + bottom tabs
            pushUiViewButtons(false);
            pushPortraitTabs();
            pushMenuBottomTabs();
        } else if (out.uiViewState == 4) {
            // Party: filter by Party_state + portrait tabs + bottom tabs
            pushUiViewButtons(true);
            pushPortraitTabs();
            pushMenuBottomTabs();
        } else if (out.uiViewState == 5) {
            // Quest: visible quest rows + bottom tabs
            pushNodeList(hot_.questList, true);
            pushUiViewButtons(false);
            pushMenuBottomTabs();
        } else if (out.uiViewState == 6) {
            pushNodeList(hot_.systemList, false);
            pushMenuBottomTabs();
        } else if (out.uiViewState == 8) {
            pushNodeList(hot_.settingList, false);
            out.widgets.push_back(UiControlWidget{
                static_cast<int>(out.widgets.size()),
                395, 50, 50, 50, true
            });
        } else if (out.uiViewState == 7) {
            static constexpr int kHelpControls[][4] = {
                {395, 50, 50, 50},
                {120, 155, 50, 50},
                {142, 32, 50, 65},
                {145, 100, 100, 80},
                {330, 100, 60, 60},
                {145, 205, 100, 100},
                {295, 195, 150, 90},
                {350, 220, 80, 80},
            };
            for (const auto& hc : kHelpControls) {
                out.widgets.push_back(UiControlWidget{
                    static_cast<int>(out.widgets.size()),
                    hc[0], hc[1], hc[2], hc[3], true
                });
            }
        } else {
            pushUiViewButtons(false);
            pushMenuBottomTabs();
        }
    }

    for (size_t i = 0; i < out.widgets.size(); ++i) {
        out.widgets[i].index = static_cast<int>(i);
    }

    bool hasClickable = false;
    bool hasSkipZone = false;
    bool hasFullscreenAdvance = false;
    for (const auto& w : out.widgets) {
        if (!w.clickable) continue;
        hasClickable = true;
        if (w.centerX >= 380 && w.centerY <= 60) {
            hasSkipZone = true;
        }
        if (w.width >= 300 && w.height >= 180) {
            hasFullscreenAdvance = true;
        }
    }
    if (out.state == 7 && !out.inGameplayField && !inPauseMenu && !inStoreOrMixture &&
        !out.popupActive && hasSkipZone && !hasFullscreenAdvance) {
        out.widgets.insert(out.widgets.begin(), UiControlWidget{0, 240, 160, 480, 320, true});
        for (size_t i = 0; i < out.widgets.size(); ++i) {
            out.widgets[i].index = static_cast<int>(i);
        }
        hasClickable = true;
    }

    const uint32_t popCntBits = static_cast<uint32_t>(std::min<size_t>(popBtns.size(), 7u));
    out.cursorSubState =
        (itemDivideActive ? 1u : 0u) |
        (mixBookActive ? 2u : 0u) |
        (aiConfigActive ? 4u : 0u) |
        ((popCntBits & 0x7u) << 3) |
        ((partySubState & 0x3u) << 6) |
        ((static_cast<uint32_t>(out.menuCharIndex) & 0x3u) << 8) |
        ((out.hasNpcTaskList ? 1u : 0u) << 10) |
        (static_cast<uint32_t>(out.widgets.size() & 0x3fu) << 11);

    out.menuCursorActive = hasClickable && (out.popupActive || inPauseMenu || inStoreOrMixture ||
                                            itemDivideActive || mixBookActive || out.inDialogEvent ||
                                            (out.isIfreeEvent && !out.inSkillEquip) || hasSkipZone ||
                                            out.state != 7);
    return out;
}

int Inotia3GameHooks::toggleShortcutPage() {
    uint32_t addr = sym("PLAYER_nShortcutIndex");
    if (!addr) return -1;
    uint8_t cur = cpu_.readU8(addr);
    uint8_t next = (cur >= 6u) ? 0u : 6u;
    cpu_.writeU8(addr, next);
    return static_cast<int>(next);
}

bool Inotia3GameHooks::triggerShortcutSlot(int slot0to5) {
    if (slot0to5 < 0 || slot0to5 > 5) return false;
    uint32_t fn = sym("VP_TouchObject_Skill");
    if (!fn) return false;
    uint32_t vpSlot = static_cast<uint32_t>(3 + slot0to5);
    cpu_.callFunction(fn, {vpSlot, 0u, 0u});
    return true;
}

bool Inotia3GameHooks::triggerAttack() {
    uint32_t fn = sym("VP_TouchObject_Pad_Fire");
    if (!fn) return false;
    cpu_.callFunction(fn, {13u, 0u, 0u});
    return true;
}

bool Inotia3GameHooks::triggerMenu() {
    uint32_t fn = sym("VP_TouchObject_Menu");
    if (!fn) return false;
    cpu_.callFunction(fn, {1u, 0u, 0u});
    return true;
}

bool Inotia3GameHooks::assignShortcutSkill(int slot0to5, uint16_t actId) {
    if (slot0to5 < 0 || slot0to5 >= 6) return false;
    uint32_t putFn = sym("PLAYER_PutShortcut");
    if (!putFn) return false;

    uint32_t pAct = 0u;
    int16_t st = hot_.STATE_nState ? cpu_.readS16(hot_.STATE_nState) : 0;
    int32_t gs = hot_.GAMESTATE_nState ? cpu_.readS32(hot_.GAMESTATE_nState) : 0;
    bool inPause = (st == 7) && ((gs >= 3 && gs <= 12) || isInSkillEquipMode());
    if (inPause && hot_.PARTY_pChar) {
        int32_t pSz = hot_.PARTY_nSize ? static_cast<int32_t>(cpu_.readU8(hot_.PARTY_nSize)) : 1;
        int32_t maxIdx = std::max<int32_t>(0, std::min<int32_t>(pSz, 3) - 1);
        int32_t mIdx = hot_.PARTY_nMenuIndex ? std::clamp<int32_t>(cpu_.readU8(hot_.PARTY_nMenuIndex), 0, maxIdx) : 0;
        pAct = cpu_.readU32(hot_.PARTY_pChar + static_cast<uint32_t>(mIdx) * 4u);
    }
    if (!pAct) {
        uint32_t pActAddr = sym("PLAYER_pActivePlayer");
        pAct = pActAddr ? cpu_.readU32(pActAddr) : 0u;
    }
    if (!pAct) return false;

    uint32_t pageAddr = sym("PLAYER_nShortcutIndex");
    uint32_t pageBase = (pageAddr && cpu_.readU8(pageAddr) >= 6u) ? 6u : 0u;
    uint32_t slot0to11 = (pageBase + static_cast<uint32_t>(slot0to5)) % 12u;
    cpu_.callFunction(putFn, {pAct, slot0to11, 1u, static_cast<uint32_t>(actId)});
    return true;
}

bool Inotia3GameHooks::triggerFullMap() {
    uint32_t fn = sym("VP_TouchObject_Map");
    if (!fn) return false;
    cpu_.callFunction(fn, {2u, 0u, 0u});
    return true;
}

bool Inotia3GameHooks::switchPartyMember(int idx0to2) {
    if (idx0to2 < 0 || idx0to2 >= 3) return false;
    uint32_t szAddr = sym("PARTY_nSize");
    int32_t sz = szAddr ? static_cast<int32_t>(cpu_.readU8(szAddr)) : 1;
    if (idx0to2 >= sz) return false;
    uint32_t fn = sym("PARTY_SetActivePlayer");
    if (fn) {
        cpu_.callFunction(fn, {static_cast<uint32_t>(idx0to2)});
        return true;
    }
    uint32_t touchChar = sym("VP_TouchObject_Char");
    if (touchChar) {
        cpu_.callFunction(touchChar, {static_cast<uint32_t>(9 + idx0to2), 0u, 0u});
        return true;
    }
    return false;
}

bool Inotia3GameHooks::cyclePartyMember() {
    uint32_t szAddr = sym("PARTY_nSize");
    int32_t sz = szAddr ? static_cast<int32_t>(cpu_.readU8(szAddr)) : 1;
    if (sz <= 1) return false;
    uint32_t fn = sym("PARTY_SetNextActivePlayerAnyway");
    if (fn) {
        cpu_.callFunction(fn, {});
        return true;
    }
    return false;
}

bool Inotia3GameHooks::triggerPopupConfirm() {
    uint32_t popAddr = sym("POPUPMSG_bOn");
    uint32_t pressAddr = sym("POPUPMSG_PressKey");
    uint32_t keysetAddr = sym("KEYSET_nData");
    bool popupOn = popAddr && (cpu_.readU8(popAddr) != 0u);
    if (popupOn && pressAddr && keysetAddr) {
        uint32_t okKey = cpu_.readU32(keysetAddr + 4u * 4u);
        cpu_.callFunction(pressAddr, {okKey});
        return true;
    }
    return false;
}

bool Inotia3GameHooks::triggerPopupNav(int dx) {
    if (dx == 0) return false;
    uint32_t popAddr = sym("POPUPMSG_bOn");
    uint32_t pressAddr = sym("POPUPMSG_PressKey");
    uint32_t keysetAddr = sym("KEYSET_nData");
    bool popupOn = popAddr && (cpu_.readU8(popAddr) != 0u);
    if (popupOn && pressAddr && keysetAddr) {
        uint32_t navKey = cpu_.readU32(keysetAddr + (dx < 0 ? 23u : 24u) * 4u);
        cpu_.callFunction(pressAddr, {navKey});
        return true;
    }
    return false;
}

bool Inotia3GameHooks::triggerGameStateKey(int keysetIndex) {
    if (!hot_.GAMESTATE_fpPressKey || !hot_.KEYSET_nData || keysetIndex < 0) return false;
    uint32_t fp = cpu_.readU32(hot_.GAMESTATE_fpPressKey);
    if (!fp) return false;
    uint32_t key = cpu_.readU32(hot_.KEYSET_nData + static_cast<uint32_t>(keysetIndex) * 4u);
    if (hot_.KEY_nCode) cpu_.writeU32(hot_.KEY_nCode, key);
    if (hot_.KEY_bPressed) cpu_.writeU8(hot_.KEY_bPressed, 1u);
    cpu_.callFunction(fp, {key});
    if (hot_.KEY_bPressed) cpu_.writeU8(hot_.KEY_bPressed, 0u);
    return true;
}

void Inotia3GameHooks::setNpcTaskIndex(int rowIdx) {
    if (rowIdx < 0 || rowIdx >= 5 || !hot_.NPCTASKLIST_nIndex) return;
    cpu_.writeU8(hot_.NPCTASKLIST_nIndex, static_cast<uint8_t>(rowIdx));
}

bool Inotia3GameHooks::selectNpcTaskAndConfirm(int rowIdx) {
    setNpcTaskIndex(rowIdx);
    return triggerGameStateKey(4);
}

bool Inotia3GameHooks::triggerEventAdvance() {
    if (!hot_.EVTSYSTEM_PressKey || !hot_.KEYSET_nData) return false;
    uint32_t okKey = cpu_.readU32(hot_.KEYSET_nData + 4u * 4u);
    if (hot_.KEY_nCode) cpu_.writeU32(hot_.KEY_nCode, okKey);
    if (hot_.KEY_bPressed) cpu_.writeU8(hot_.KEY_bPressed, 1u);
    cpu_.callFunction(hot_.EVTSYSTEM_PressKey, {okKey});
    if (hot_.KEY_bPressed) cpu_.writeU8(hot_.KEY_bPressed, 0u);
    return true;
}

SafeBackResult Inotia3GameHooks::triggerSafeBack(const std::function<void()>& queueBackKey) {
    uint32_t popAddr = sym("POPUPMSG_bOn");
    uint32_t pressAddr = sym("POPUPMSG_PressKey");
    uint32_t keysetAddr = sym("KEYSET_nData");
    bool popupOn = popAddr && (cpu_.readU8(popAddr) != 0u);
    if (popupOn && pressAddr && keysetAddr) {
        uint32_t closeKey = cpu_.readU32(keysetAddr + 18u * 4u);
        cpu_.callFunction(pressAddr, {closeKey});
        return SafeBackResult::PopupDismissed;
    }

    uint32_t stateAddr = sym("STATE_nState");
    uint32_t gsAddr = sym("GAMESTATE_nState");
    int16_t state = stateAddr ? cpu_.readS16(stateAddr) : 0;
    int32_t gs = gsAddr ? cpu_.readS32(gsAddr) : 0;
    if (state == 5) return SafeBackResult::Ignored;
    if (state == 7 && (gs < 3 || gs > 12)) return SafeBackResult::Ignored;

    if (queueBackKey) queueBackKey();
    return SafeBackResult::MenuBack;
}

} // namespace inotia3
