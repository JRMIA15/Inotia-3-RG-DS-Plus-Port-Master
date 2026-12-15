#pragma once

#include "hle_arm_cpu.hpp"
#include "hle_elf_loader.hpp"
#include "hle_libc.hpp"

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace inotia3 {

enum class NativeHudVisibility {
    Auto,
    HideAll,
    ShowNative,
};

enum class NativeLayoutPreset {
    RgdsClean,
    PcDiablo,
    AndroidModern,
    Classic,
};

struct NativeVpSlotOverride {
    int32_t x = 0;
    int32_t y = 0;
    int32_t scale = 100;
    bool visible = true;
};

struct NativeVpSlotInfo {
    int slot = 0;
    std::string label;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t centerX = 0;
    int32_t centerY = 0;
    int32_t baseW = 0;
    int32_t baseH = 0;
    int32_t scale = 100;
    bool visible = false;
};

class NativeVpLayoutController {
public:
    static constexpr int kVpSlotCount = 15;
    static constexpr uint32_t kVpStructStride = 0x8cu;

    NativeVpLayoutController(ArmCpu& cpu, const LoadedElf& elf,
                             NativeLayoutPreset preset = NativeLayoutPreset::RgdsClean);

    bool isCaptured() const { return captured_; }
    NativeLayoutPreset preset() const { return preset_; }
    bool isSlotHidden(int slot) const { return hiddenSlots_.count(slot) > 0; }

    void captureOriginalSlots();
    void setPreset(NativeLayoutPreset preset, bool clearOverrides = false);
    void applyActiveLayout();
    void applySkillEquipLayout(bool showAllOriginal = false);
    NativeVpSlotInfo getSlotRect(int slot) const;
    std::vector<NativeVpSlotInfo> getSlotRects() const;

private:
    struct CapturedVpSlot {
        int slot = 0;
        int32_t state = 0;
        int32_t x = 0;
        int32_t y = 0;
        int32_t baseW = 48;
        int32_t baseH = 48;
        int32_t scale = 100;
    };

    ArmCpu& cpu_;
    uint32_t gVpControlAddr_ = 0;
    NativeLayoutPreset preset_ = NativeLayoutPreset::RgdsClean;
    std::unordered_map<int, NativeVpSlotOverride> overrides_;
    bool captured_ = false;
    std::unordered_map<int, CapturedVpSlot> originalSlots_;
    std::set<int> hiddenSlots_;

    bool getPresetBaseForSlot(int slot, NativeVpSlotOverride& out) const;
};

enum class DiabloMovementMode {
    Idle,
    WalkPoint,
    ChaseTarget,
};

struct DiabloClickResult {
    bool accepted = false;
    DiabloMovementMode mode = DiabloMovementMode::Idle;
    int32_t worldX = 0;
    int32_t worldY = 0;
    uint32_t targetPtr = 0;
};

struct DiabloMovementState {
    bool active = false;
    DiabloMovementMode mode = DiabloMovementMode::Idle;
    int32_t worldX = 0;
    int32_t worldY = 0;
    int32_t playerX = 0;
    int32_t playerY = 0;
    uint32_t targetPtr = 0;
};

class DiabloMovementController {
public:
    DiabloMovementController(ArmCpu& cpu, const LoadedElf& elf);

    std::pair<int32_t, int32_t> screenToWorld(int32_t gx, int32_t gy) const;
    bool isBlocking(int32_t worldX, int32_t worldY) const;
    bool findNearestWalkable(int32_t worldX, int32_t worldY, int32_t& outX, int32_t& outY) const;
    uint32_t findEntityNear(int32_t worldX, int32_t worldY, uint32_t ignorePtr) const;

    DiabloClickResult issueClickCommand(int32_t gx, int32_t gy, bool allowTarget = true);
    DiabloClickResult issueWorldMove(int32_t worldX, int32_t worldY);
    bool stepInDirection(int dx, int dy);
    void setHeldDirection(int dx, int dy, float analogX = 0.0f, float analogY = 0.0f);
    void clearHeldDirection();
    bool hasHeldDirection() const { return heldDx_ != 0 || heldDy_ != 0 || heldNativeDir_ >= 0; }
    bool stepHeldDirection();
    void syncNativeHeldKeyBeforeTick();
    void tickMovementStep(const std::function<void()>& onTargetReached);
    void cancel();
    void resetState();
    DiabloMovementState getState() const;

private:
    ArmCpu& cpu_;
    struct Syms {
        uint32_t PLAYER_pActivePlayer = 0;
        uint32_t MAP_nID = 0;
        uint32_t MAP_nW = 0;
        uint32_t MAP_nH = 0;
        uint32_t MAP_nFocusX = 0;
        uint32_t MAP_nFocusY = 0;
        uint32_t MAP_IsBlockingByPixel = 0;
        uint32_t CHAR_SearchPathAsLocation = 0;
        uint32_t CHAR_MoveAsPath = 0;
        uint32_t CHAR_RemovePath = 0;
        uint32_t CHARSYSTEM_FindByLocation = 0;
        uint32_t CHAR_SetTarget = 0;
        uint32_t CHAR_SearchPathAsTarget = 0;
        uint32_t STATE_nState = 0;
        uint32_t GAMESTATE_nState = 0;
        uint32_t POPUPMSG_bOn = 0;
        uint32_t NPCPopup = 0;
        uint32_t isChoicePopupActive = 0;
        uint32_t WipeOutPopup = 0;
        uint32_t GAMEPLAY_GoMapLinkByChar = 0;
        uint32_t GAMEPLAY_CheckMapLink = 0;
        uint32_t CHAR_SetDirection = 0;
        uint32_t CHAR_Move = 0;
        uint32_t CHAR_GetAttr = 0;
        uint32_t UTIL_GetDirection = 0;
        uint32_t SAVE_IsOK = 0;
        uint32_t SAVE_Save = 0;
        uint32_t EVTSYSTEM_CheckAllEvent = 0;
        uint32_t CHAR_StartActionID = 0;
        uint32_t CHAR_SetActionID = 0;
        uint32_t handleCletEvent_Key = 0;
        uint32_t KEYSET_nData = 0;
        uint32_t KEY_bPressed = 0;
        uint32_t KEY_nCode = 0;
    } syms_;

    bool active_ = false;
    DiabloMovementMode mode_ = DiabloMovementMode::Idle;
    int32_t destX_ = 0;
    int32_t destY_ = 0;
    uint32_t targetPtr_ = 0;
    int32_t mapId_ = -1;
    uint32_t playerPtr_ = 0;
    int32_t lastPlayerX_ = 0;
    int32_t lastPlayerY_ = 0;
    int stuckTicks_ = 0;
    bool cornerSlideAttempted_ = false;
    bool resumeDestAfterSlide_ = false;
    int heldDx_ = 0;
    int heldDy_ = 0;
    int heldNativeDir_ = -1; // 0=LEFT, 1=RIGHT, 2=UP, 3=DOWN
    bool wasWalking_ = false;
    uint8_t walkFrame_ = 0;

    uint32_t getActivePlayerPtr() const;
    bool isPopupActive() const;
    bool isInGameplayField() const;
    std::pair<int32_t, int32_t> getMapBoundsPx() const;
    bool tryTriggerMapLink(uint32_t pAct, int dx = 0, int dy = 0);
    void advanceWalkAnimFrame(uint32_t pAct);
    void resetWalkAnimToIdle(uint32_t pAct);
};

struct UiControlWidget {
    int index = 0;
    int32_t centerX = 0;
    int32_t centerY = 0;
    int32_t width = 0;
    int32_t height = 0;
    bool clickable = false;
    int npcTaskRow = -1;
};

struct GameUiSnapshot {
    int16_t state = 0;
    int32_t gameState = 0;
    int32_t uiViewState = 0;
    int32_t mapId = -1;
    uint8_t partySize = 0;
    uint8_t menuCharIndex = 0;
    uint32_t cursorSubState = 0;
    bool popupActive = false;
    bool msgPopupActive = false;
    bool npcPopupActive = false;
    bool choicePopupActive = false;
    bool hasNpcTaskList = false;
    bool inDialogEvent = false;
    bool isIfreeEvent = false;
    bool menuCursorActive = false;
    bool inGameplayField = false;
    bool inSkillEquip = false;
    uint8_t shortcutPageIndex = 0;
    std::vector<bool> shortcutOccupied;
    std::vector<UiControlWidget> widgets;
};

enum class SafeBackResult {
    PopupDismissed,
    MenuBack,
    Ignored,
};

struct GameHookOptions {
    NativeHudVisibility nativeHudVisibility = NativeHudVisibility::HideAll;
    int targetLogicFps = 20;
    NativeLayoutPreset nativeLayoutPreset = NativeLayoutPreset::RgdsClean;
    std::function<void()> onDiabloTargetReached;
    bool skipHubPopup = true;
    bool declutterOnlineMenu = true;
    bool enableSaveBackups = true;
};

class Inotia3GameHooks {
public:
    NativeVpLayoutController nativeLayout;
    DiabloMovementController diabloMovement;

    Inotia3GameHooks(ArmCpu& cpu, LibcHle& libc, const LoadedElf& elf, const GameHookOptions& opts = {});

    const std::vector<std::string>& installedHooks() const { return installedHooks_; }
    NativeHudVisibility nativeHudVisibility() const { return nativeHudVisibility_; }
    void setNativeHudVisibility(NativeHudVisibility mode) { nativeHudVisibility_ = mode; }

    int targetLogicFps() const { return targetLogicFps_; }
    void setTargetLogicFps(int fps);

    bool shouldSuppressVpSlot(int idx) const;
    bool isInSkillEquipMode() const;
    void syncSkillEquipLayoutAfterLoad();
    GameUiSnapshot readGameUiSnapshot() const;

    int toggleShortcutPage();
    bool triggerShortcutSlot(int slot0to5);
    bool assignShortcutSkill(int slot0to5, uint16_t actId);
    bool triggerAttack();
    bool triggerMenu();
    bool triggerFullMap();
    bool switchPartyMember(int idx0to2);
    bool cyclePartyMember();
    bool triggerPopupConfirm();
    bool triggerPopupNav(int dx);
    bool triggerGameStateKey(int keysetIndex);
    void setNpcTaskIndex(int rowIdx);
    bool selectNpcTaskAndConfirm(int rowIdx);
    bool triggerEventAdvance();
    SafeBackResult triggerSafeBack(const std::function<void()>& queueBackKey);

    uint32_t sym(const std::string& name) const;

private:
    struct HotSyms {
        uint32_t STATE_nState = 0;
        uint32_t GAMESTATE_nState = 0;
        uint32_t MAP_nID = 0;
        uint32_t POPUPMSG_bOn = 0;
        uint32_t POPUPMSG_nType = 0;
        uint32_t POPUPMSG_nIndex = 0;
        uint32_t popup = 0;
        uint32_t NPCPopup = 0;
        uint32_t WipeOutPopup = 0;
        uint32_t isChoicePopupActive = 0;
        uint32_t choiceButton = 0;
        uint32_t CHOICE_nItemCount = 0;
        uint32_t CHOICE_nFocusIndex = 0;
        uint32_t g_popUpButton = 0;
        uint32_t NPCTASKLIST_nCount = 0;
        uint32_t NPCTASKLIST_nIndex = 0;
        uint32_t PARTY_nSize = 0;
        uint32_t PARTY_nMenuIndex = 0;
        uint32_t PARTY_pChar = 0;
        uint32_t Party_state = 0;
        uint32_t TouchUIView_bAIConfig = 0;
        uint32_t questList = 0;
        uint32_t MIXSYSTEM_pRecipeBox = 0;
        uint32_t UI_ItemDivideIsOn = 0;
        uint32_t IsIfreeEvent = 0;
        uint32_t UI_listControl = 0;
        uint32_t PLAYER_nShortcutIndex = 0;
        uint32_t PLAYER_ShortcutBar = 0;
        uint32_t g_uiView = 0;
        uint32_t systemList = 0;
        uint32_t settingList = 0;
        uint32_t KEYSET_nData = 0;
        uint32_t POPUPMSG_PressKey = 0;
        uint32_t GAMESTATE_fpPressKey = 0;
        uint32_t KEY_nCode = 0;
        uint32_t KEY_bPressed = 0;
        uint32_t EVTSYSTEM_PressKey = 0;
    } hot_;
    ArmCpu& cpu_;
    LibcHle& libc_;
    const LoadedElf& elf_;

    NativeHudVisibility nativeHudVisibility_ = NativeHudVisibility::HideAll;
    int targetLogicFps_ = 20;
    bool skipHubPopup_ = true;
    bool declutterOnlineMenu_ = true;
    bool enableSaveBackups_ = true;
    std::function<void()> onDiabloTargetReached_;

    std::set<uint32_t> blockedDrawCallbacks_;
    std::vector<std::string> installedHooks_;
    std::unordered_map<std::string, uint32_t> syms_;
    bool vpLayoutPendingCapture_ = false;
    bool inSkillEquipHook_ = false;
    bool inCustomizeHook_ = false;

    void resolveSymbols();
    void installAllHooks();
};

} // namespace inotia3
