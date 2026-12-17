#include "hud_bottom.hpp"
#include "bitmap_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace inotia3 {

namespace {

struct RgbaColor {
    uint8_t r, g, b, a;
};

constexpr RgbaColor kColBg{24, 18, 13, 255};          // #18120D warm walnut grimoire base
constexpr RgbaColor kColHudHdr{44, 30, 21, 255};      // #2C1E15 crimson-oak header strip
constexpr RgbaColor kColSurface{42, 32, 24, 255};     // #2A2018 aged leather/oak panel
constexpr RgbaColor kColElevated{56, 43, 31, 255};    // #382B1F raised carved plaque
constexpr RgbaColor kColHover{78, 58, 38, 255};       // #4E3A26 illuminated bronze
constexpr RgbaColor kColPressed{104, 76, 44, 255};    // #684C2C burnished gold press
constexpr RgbaColor kColSocket{18, 13, 10, 255};      // #120D0A deep iron icon well
constexpr RgbaColor kColText{245, 236, 216, 255};     // #F5ECD8 warm parchment ink
constexpr RgbaColor kColMuted{202, 184, 152, 255};    // #CAB898 secondary label
constexpr RgbaColor kColDimText{134, 118, 96, 255};   // empty slot ink
constexpr RgbaColor kColGold{214, 162, 62, 255};      // #D6A23E Carnia burnished gold
constexpr RgbaColor kColGoldHi{255, 228, 136, 255};   // bright gold accent
constexpr RgbaColor kColBrass{158, 132, 96, 255};     // #9E8460 carved bronze edge
constexpr RgbaColor kColDanger{236, 92, 82, 255};     // critical HP pulse

constexpr int kPressIdMenuOk = 100;
constexpr int kPressIdMenuResume = 101;
constexpr int kPressIdMenuBack = 102;
constexpr int kPressIdMenuPage = 103;
constexpr int kPressIdMenuSave = 104;
constexpr int kPressIdMenuLoad = 105;
constexpr int kPressIdMenuDel = 106;
constexpr int kPressIdMenuTabBase = 140;
constexpr int kPressIdLearnedBase = 160;
constexpr int kPressIdMenuSlotBase = 180;

constexpr int kPressIdCutNext = 120;
constexpr int kPressIdCutSkip = 121;
constexpr int kPressIdCutSpeed = 122;
constexpr int kPressIdCutSave = 124;
constexpr int kPressIdCutLoad = 125;
constexpr int kPressIdCutDel = 126;

constexpr int kPressIdMap = 10;
constexpr int kPressIdMenu = 11;
constexpr int kPressIdBind = 12;
constexpr int kPressIdSpeed = 13;
constexpr int kPressIdBindBase = 20;
constexpr int kPressIdPartyBase = 30;
constexpr int kPressIdSlotBase = 40;
constexpr int kPressIdSave = 47;
constexpr int kPressIdLoad = 48;
constexpr int kPressIdDel = 49;
constexpr int kPressIdSaveSlotBase = 60;

SDL_Rect pauseDockSlotRect(int idx, int oy) {
    return {268 + idx * 64, oy + 689, 58, 70};
}

SDL_Rect menuTabRect(int idx, int oy) {
    return {24 + idx * 136, oy + 16, 128, 58};
}

SDL_Rect learnedSkillRect(int idx, int oy) {
    int col = idx % 4;
    int row = idx / 4;
    return {36 + col * 128, oy + 144 + row * 244, 120, 232};
}

SDL_Rect menuSkillSlotRect(int idx, int oy) {
    int col = idx % 3;
    int row = idx / 3;
    return {590 + col * 132, oy + 144 + row * 244, 122, 232};
}

void drawWrappedLabelCentered(SDL_Renderer* ren, int cx, int y, size_t maxCharsPerLine,
                              const std::string& text, uint8_t r, uint8_t g, uint8_t b) {
    if (text.size() <= maxCharsPerLine) {
        BitmapText::drawCenteredShadowed(ren, cx, y, 1, text, r, g, b);
        return;
    }
    size_t split = text.rfind(' ', maxCharsPerLine);
    std::string line1, line2;
    if (split != std::string::npos && split > 0) {
        line1 = text.substr(0, split);
        line2 = text.substr(split + 1);
    } else {
        line1 = text.substr(0, maxCharsPerLine);
        line2 = text.substr(maxCharsPerLine);
    }
    if (line2.size() > maxCharsPerLine) line2 = line2.substr(0, maxCharsPerLine);
    BitmapText::drawCenteredShadowed(ren, cx, y, 1, line1, r, g, b);
    if (!line2.empty()) {
        BitmapText::drawCenteredShadowed(ren, cx, y + 13, 1, line2, r, g, b);
    }
}

SDL_Rect cutsceneSlotRect(int idx, int oy) {
    return {520 + idx * 116, oy + 392, 108, 44};
}

SDL_Rect deckSlotRect(int idx, int oy) {
    // S1..S4 row at top of Command Deck slot 7 (762, 598, 234, 136)
    return {762 + idx * 60, oy + 598, 54, 42};
}

SDL_Rect cmdActionBtnRect(int idx, int oy) {
    return {24 + idx * 120, oy + 368, 112, 54};
}

SDL_Rect deckSaveRect(int oy) { return {762, oy + 648, 74, 86}; }
SDL_Rect deckLoadRect(int oy) { return {842, oy + 648, 74, 86}; }
SDL_Rect deckDelRect(int oy) { return {922, oy + 648, 74, 86}; }

void drawItemCountBadge(SDL_Renderer* ren, const SDL_Rect& socket, int itemCount) {
    if (itemCount < 0) return;
    char cntTxt[16];
    if (itemCount > 999) {
        std::snprintf(cntTxt, sizeof(cntTxt), "999+");
    } else {
        std::snprintf(cntTxt, sizeof(cntTxt), "x%d", itemCount);
    }
    const int scale = (std::strlen(cntTxt) <= 3) ? 2 : 1;
    const int tw = BitmapText::measureWidth(cntTxt, scale);
    const int th = 8 * scale;
    const int padX = (scale == 2) ? 5 : 4;
    const int padY = (scale == 2) ? 3 : 2;
    const int bw = tw + padX * 2;
    const int bh = th + padY * 2;
    SDL_Rect pill{socket.x + socket.w - bw + 4, socket.y + socket.h - bh + 4, bw, bh};

    const bool depleted = (itemCount == 0);
    SDL_SetRenderDrawColor(ren, 10, 8, 6, 255);
    SDL_Rect shadow{pill.x - 1, pill.y - 1, pill.w + 2, pill.h + 2};
    SDL_RenderDrawRect(ren, &shadow);

    SDL_SetRenderDrawColor(ren, depleted ? 62 : 18, depleted ? 20 : 14, depleted ? 20 : 11, 255);
    SDL_RenderFillRect(ren, &pill);
    SDL_SetRenderDrawColor(ren, depleted ? 236 : 156, depleted ? 92 : 206, depleted ? 82 : 134, 255);
    SDL_RenderDrawRect(ren, &pill);

    BitmapText::drawShadowed(ren, pill.x + padX, pill.y + padY, scale, cntTxt,
                             depleted ? 255 : 250,
                             depleted ? 168 : 244,
                             depleted ? 156 : 226);
}

void drawSlotPill(SDL_Renderer* ren, const SDL_Rect& r, int idx, bool selected,
                  bool exists, bool pressed) {
    RgbaColor fill = pressed ? kColPressed : (selected ? kColHover : kColElevated);
    SDL_SetRenderDrawColor(ren, 10, 8, 6, 255);
    SDL_Rect sh{r.x - 1, r.y - 1, r.w + 2, r.h + 2};
    SDL_RenderDrawRect(ren, &sh);
    SDL_SetRenderDrawColor(ren, fill.r, fill.g, fill.b, fill.a);
    SDL_RenderFillRect(ren, &r);
    SDL_SetRenderDrawColor(ren, selected ? kColGoldHi.r : 108,
                           selected ? kColGoldHi.g : 92,
                           selected ? kColGoldHi.b : 74, 255);
    SDL_RenderDrawRect(ren, &r);
    char tag[16];
    std::snprintf(tag, sizeof(tag), "S%d", std::clamp(idx, 0, 99) + 1);
    BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + std::max(4, (r.h - 16) / 2 - 3),
                                     2, tag,
                                     selected ? kColGoldHi.r : kColText.r,
                                     selected ? kColGoldHi.g : kColText.g,
                                     selected ? kColGoldHi.b : kColText.b);
    SDL_Rect pip{r.x + (r.w - 18) / 2, r.y + r.h - 9, 18, 4};
    SDL_SetRenderDrawColor(ren, exists ? 92 : 46, exists ? 210 : 40, exists ? 132 : 36, 255);
    SDL_RenderFillRect(ren, &pip);
}

void drawCooldownOverlay(SDL_Renderer* ren, const SDL_Rect& iconDst, const LiveShortcutSlot& slot, int scale) {
    if (!slot.occupied) return;
    if (slot.cooldownRatio > 0.0f) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        int fillH = std::clamp(static_cast<int>(std::lround(slot.cooldownRatio * static_cast<float>(iconDst.h))),
                               2, iconDst.h);
        SDL_Rect cur{iconDst.x, iconDst.y + iconDst.h - fillH, iconDst.w, fillH};
        SDL_SetRenderDrawColor(ren, 8, 10, 16, 198);
        SDL_RenderFillRect(ren, &cur);
        SDL_Rect line{iconDst.x, cur.y, iconDst.w, std::max(2, scale)};
        SDL_SetRenderDrawColor(ren, 235, 178, 72, 235);
        SDL_RenderFillRect(ren, &line);

        char cdTxt[16];
        if (slot.cooldownRemainingSec < 3.0f) {
            std::snprintf(cdTxt, sizeof(cdTxt), "%.1fs", std::max(0.1f, slot.cooldownRemainingSec));
        } else {
            std::snprintf(cdTxt, sizeof(cdTxt), "%ds", std::max(1, static_cast<int>(std::ceil(slot.cooldownRemainingSec))));
        }
        BitmapText::drawCenteredShadowed(ren, iconDst.x + iconDst.w / 2,
                                         iconDst.y + (iconDst.h - 8 * scale) / 2,
                                         scale, cdTxt, 255, 226, 132);
    } else if (slot.lowMp) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 22, 50, 118, 140);
        SDL_RenderFillRect(ren, &iconDst);
        int bw = 18 * scale / 2 + 12;
        SDL_Rect badge{iconDst.x + iconDst.w - bw, iconDst.y + iconDst.h - (8 * scale + 4), bw, 8 * scale + 4};
        SDL_SetRenderDrawColor(ren, 24, 48, 96, 230);
        SDL_RenderFillRect(ren, &badge);
        SDL_SetRenderDrawColor(ren, 110, 175, 250, 230);
        SDL_RenderDrawRect(ren, &badge);
        BitmapText::drawCenteredShadowed(ren, badge.x + badge.w / 2, badge.y + (badge.h - 8) / 2, 1, "MP", 170, 218, 255);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

bool hitRect(int x, int y, const SDL_Rect& r) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

SDL_Rect partyCardRect(int idx, int oy) {
    return {520, oy + 48 + idx * 110, 480, 102};
}

SDL_Rect bindPillRect(int btnIdx, int oy) {
    return {520 + btnIdx * 162, oy + 386, 154, 46};
}

SDL_Rect skillBtnRect(int idx, int oy) {
    int col = idx % 4;
    int row = idx / 4;
    return {24 + col * 246, oy + 448 + row * 150, 234, 136};
}

int computeMinimapScale(const MapData& map) {
    if (map.width <= 0 || map.height <= 0) return 1;
    return std::clamp(std::min(452 / static_cast<int>(map.width), 288 / static_cast<int>(map.height)), 1, 8);
}

void computeMinimapOrigin(const MapData& map, int oy, int& outX, int& outY, int& outScale) {
    outScale = computeMinimapScale(map);
    int mw = std::max(1, static_cast<int>(map.width) * outScale);
    int mh = std::max(1, static_cast<int>(map.height) * outScale);
    outX = 28 + (464 - mw) / 2;
    outY = oy + 53 + (300 - mh) / 2;
}


void drawBevelFrame(SDL_Renderer* ren, const SDL_Rect& r, RgbaColor fill,
                    bool activeRim, bool pressed, bool withRivets = false) {
    if (r.w < 4 || r.h < 4) return;
    SDL_Rect shadow{r.x - 1, r.y - 1, r.w + 2, r.h + 2};
    SDL_SetRenderDrawColor(ren, 10, 8, 6, 255);
    SDL_RenderDrawRect(ren, &shadow);

    SDL_SetRenderDrawColor(ren, fill.r, fill.g, fill.b, fill.a);
    SDL_RenderFillRect(ren, &r);
    if (r.h >= 18 && !pressed) {
        SDL_Rect sheen{r.x + 2, r.y + 2, r.w - 4, std::max(4, r.h / 4)};
        SDL_SetRenderDrawColor(ren,
                               static_cast<uint8_t>(std::min(255, fill.r + 12)),
                               static_cast<uint8_t>(std::min(255, fill.g + 10)),
                               static_cast<uint8_t>(std::min(255, fill.b + 8)), 255);
        SDL_RenderFillRect(ren, &sheen);
    }

    if (pressed) {
        SDL_SetRenderDrawColor(ren, 16, 12, 10, 255);
        SDL_RenderDrawLine(ren, r.x, r.y, r.x + r.w - 1, r.y);
        SDL_RenderDrawLine(ren, r.x, r.y, r.x, r.y + r.h - 1);
        SDL_SetRenderDrawColor(ren, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b, 255);
        SDL_RenderDrawLine(ren, r.x, r.y + r.h - 1, r.x + r.w - 1, r.y + r.h - 1);
        SDL_RenderDrawLine(ren, r.x + r.w - 1, r.y, r.x + r.w - 1, r.y + r.h - 1);
    } else if (activeRim) {
        SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
        SDL_RenderDrawRect(ren, &r);
        SDL_Rect inner{r.x + 1, r.y + 1, r.w - 2, r.h - 2};
        SDL_SetRenderDrawColor(ren, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b, 255);
        SDL_RenderDrawRect(ren, &inner);
    } else {
        SDL_SetRenderDrawColor(ren, 114, 94, 70, 255);
        SDL_RenderDrawRect(ren, &r);
        SDL_SetRenderDrawColor(ren, kColBrass.r, kColBrass.g, kColBrass.b, 255);
        SDL_RenderDrawLine(ren, r.x, r.y, r.x + r.w - 1, r.y);
        SDL_RenderDrawLine(ren, r.x, r.y, r.x, r.y + r.h - 1);
    }

    if (withRivets && r.w >= 32 && r.h >= 32) {
        const int rx[2] = {r.x + 4, r.x + r.w - 8};
        const int ry[2] = {r.y + 4, r.y + r.h - 8};
        for (int yy : ry) {
            for (int xx : rx) {
                SDL_Rect rv{xx, yy, 4, 4};
                SDL_SetRenderDrawColor(ren, activeRim ? kColGoldHi.r : kColBrass.r,
                                       activeRim ? kColGoldHi.g : kColBrass.g,
                                       activeRim ? kColGoldHi.b : kColBrass.b, 255);
                SDL_RenderFillRect(ren, &rv);
                SDL_Rect core{xx + 1, yy + 1, 2, 2};
                SDL_SetRenderDrawColor(ren, 34, 24, 16, 255);
                SDL_RenderFillRect(ren, &core);
            }
        }
    }
}

void drawKeycapTag(SDL_Renderer* ren, int rightX, int y, const char* tag) {
    int tw = BitmapText::measureWidth(tag, 2);
    int w = tw + 12;
    SDL_Rect cap{rightX - w, y, w, 24};
    SDL_SetRenderDrawColor(ren, 48, 36, 20, 255);
    SDL_RenderFillRect(ren, &cap);
    SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
    SDL_RenderDrawRect(ren, &cap);
    BitmapText::drawShadowed(ren, cap.x + 6, cap.y + 5, 2, tag, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
}

} // namespace

void HudBottom::shutdown() {
    if (bgCacheTex_) {
        SDL_DestroyTexture(bgCacheTex_);
        bgCacheTex_ = nullptr;
    }
    bgCacheRen_ = nullptr;
    bgCacheReady_ = false;
}

bool HudBottom::tickVisualState(uint32_t nowMs, const LivePartyState& party) {
    bool changed = false;
    if (pressedId_ >= 0 && static_cast<int32_t>(nowMs - pressedUntilMs_) >= 0) {
        pressedId_ = -1;
        changed = true;
    }
    if (deleteConfirmSlot_ >= 0 && static_cast<int32_t>(nowMs - deleteConfirmUntilMs_) >= 0) {
        deleteConfirmSlot_ = -1;
        changed = true;
    }
    bool anyCritical = false;
    for (int i = 0; i < 3; ++i) {
        const auto& m = party.members[static_cast<size_t>(i)];
        if (m.present && m.maxHp > 0 && m.hp * 4 < m.maxHp) {
            anyCritical = true;
            break;
        }
    }
    bool nextBlink = anyCritical && (((nowMs / 450u) & 1u) != 0u);
    if (nextBlink != critBlinkOn_) {
        critBlinkOn_ = nextBlink;
        changed = true;
    }
    return changed;
}

BottomHudAction HudBottom::handleTouch(const InputState& input, const MapData& map,
                                       BottomScreenMode mode, bool inGameplayField,
                                       bool inPauseMenu,
                                       int activeSaveSlot,
                                       const std::array<bool, 4>& slotExists,
                                       const LivePartyState* party) {
    BottomHudAction out;

    const int tx = input.touchX;
    const int ty = input.touchY;
    const int safeSlot = std::clamp(activeSaveSlot, 0, 3);
    const uint32_t nowMs = SDL_GetTicks();
    auto markPressed = [&](int id) {
        pressedId_ = id;
        pressedUntilMs_ = nowMs + 130u;
    };
    auto handleDeleteTap = [&](int pressId) {
        markPressed(pressId);
        if (!slotExists[static_cast<size_t>(safeSlot)]) {
            deleteConfirmSlot_ = -1;
            out.deleteSave = true;
            return;
        }
        if (deleteConfirmSlot_ == safeSlot && static_cast<int32_t>(nowMs - deleteConfirmUntilMs_) < 0) {
            deleteConfirmSlot_ = -1;
            out.deleteSave = true;
        } else {
            deleteConfirmSlot_ = safeSlot;
            deleteConfirmUntilMs_ = nowMs + 3000u;
            out.deleteArmed = true;
        }
    };

    if (mode == BottomScreenMode::MenuDeck) {
        bindMode_ = false;
        if (input.touchJustPressed) {
            if (inPauseMenu) {
                for (int t = 0; t < 6; ++t) {
                    if (hitRect(tx, ty, menuTabRect(t, 0))) {
                        markPressed(kPressIdMenuTabBase + t);
                        out.selectMenuTab = t;
                        return out;
                    }
                }
                if (hitRect(tx, ty, {848, 16, 152, 58})) {
                    markPressed(kPressIdMenuResume);
                    out.openMenu = true;
                    return out;
                }
                if (hitRect(tx, ty, {872, 96, 116, 36})) {
                    markPressed(kPressIdMenuPage);
                    out.togglePage = true;
                    return out;
                }
                for (int i = 0; i < 8; ++i) {
                    if (hitRect(tx, ty, learnedSkillRect(i, 0))) {
                        if (party && !party->learnedSkills[static_cast<size_t>(i)].learned) {
                            return out;
                        }
                        markPressed(kPressIdLearnedBase + i);
                        selectedSkillIdx_ = (selectedSkillIdx_ == i) ? -1 : i;
                        return out;
                    }
                }
                for (int i = 0; i < 6; ++i) {
                    if (hitRect(tx, ty, menuSkillSlotRect(i, 0))) {
                        markPressed(kPressIdMenuSlotBase + i);
                        if (selectedSkillIdx_ >= 0) {
                            out.selectedLearnedSkill = selectedSkillIdx_;
                            out.assignSkillSlot = i;
                            selectedSkillIdx_ = -1;
                        } else {
                            out.castSlotIndex = i;
                        }
                        return out;
                    }
                }
                if (hitRect(tx, ty, {16, 689, 118, 70})) { markPressed(kPressIdMenuOk); out.advanceDialog = true; return out; }
                if (hitRect(tx, ty, {142, 689, 118, 70})) { markPressed(kPressIdMenuBack); out.safeBack = true; return out; }
                for (int s = 0; s < 4; ++s) {
                    if (hitRect(tx, ty, pauseDockSlotRect(s, 0))) {
                        markPressed(kPressIdSaveSlotBase + s);
                        deleteConfirmSlot_ = -1;
                        out.selectSaveSlot = s;
                        return out;
                    }
                }
                if (hitRect(tx, ty, {532, 689, 154, 70})) { markPressed(kPressIdMenuSave); deleteConfirmSlot_ = -1; out.quickSave = true; return out; }
                if (hitRect(tx, ty, {694, 689, 154, 70})) { markPressed(kPressIdMenuLoad); deleteConfirmSlot_ = -1; out.quickLoad = true; return out; }
                if (hitRect(tx, ty, {856, 689, 152, 70})) { handleDeleteTap(kPressIdMenuDel); return out; }
            } else {
                if (hitRect(tx, ty, {48, 188, 444, 156})) { markPressed(kPressIdCutNext); out.advanceDialog = true; return out; }
                if (hitRect(tx, ty, {532, 188, 444, 156})) { markPressed(kPressIdMenuBack); out.safeBack = true; return out; }
                if (hitRect(tx, ty, {48, 392, 444, 108})) { markPressed(kPressIdCutSpeed); out.toggleFastForward = true; return out; }
                for (int s = 0; s < 4; ++s) {
                    if (hitRect(tx, ty, cutsceneSlotRect(s, 0))) {
                        markPressed(kPressIdSaveSlotBase + s);
                        deleteConfirmSlot_ = -1;
                        out.selectSaveSlot = s;
                        return out;
                    }
                }
                if (hitRect(tx, ty, {520, 444, 146, 56})) { markPressed(kPressIdCutSave); deleteConfirmSlot_ = -1; out.quickSave = true; return out; }
                if (hitRect(tx, ty, {674, 444, 146, 56})) { markPressed(kPressIdCutLoad); deleteConfirmSlot_ = -1; out.quickLoad = true; return out; }
                if (hitRect(tx, ty, {828, 444, 148, 56})) { handleDeleteTap(kPressIdCutDel); return out; }
            }
        }
        return out;
    }

    if (mode == BottomScreenMode::CutsceneDeck) {
        bindMode_ = false;
        if (input.touchJustPressed) {
            if (hitRect(tx, ty, {48, 188, 444, 156})) { markPressed(kPressIdCutNext); out.advanceDialog = true; return out; }
            if (hitRect(tx, ty, {532, 188, 444, 156})) { markPressed(kPressIdCutSkip); out.skipCutscene = true; return out; }
            if (hitRect(tx, ty, {48, 392, 444, 108})) { markPressed(kPressIdCutSpeed); out.toggleFastForward = true; return out; }
            for (int s = 0; s < 4; ++s) {
                if (hitRect(tx, ty, cutsceneSlotRect(s, 0))) {
                    markPressed(kPressIdSaveSlotBase + s);
                    deleteConfirmSlot_ = -1;
                    out.selectSaveSlot = s;
                    return out;
                }
            }
            if (hitRect(tx, ty, {520, 444, 146, 56})) { markPressed(kPressIdCutSave); deleteConfirmSlot_ = -1; out.quickSave = true; return out; }
            if (hitRect(tx, ty, {674, 444, 146, 56})) { markPressed(kPressIdCutLoad); deleteConfirmSlot_ = -1; out.quickLoad = true; return out; }
            if (hitRect(tx, ty, {828, 444, 148, 56})) { handleDeleteTap(kPressIdCutDel); return out; }
        }
        return out;
    }

    if (!input.touchDown && !input.touchJustPressed) return out;

    // Zone 1 4-button row across 472px
    const SDL_Rect btnMap = cmdActionBtnRect(0, 0);
    const SDL_Rect btnMenu = cmdActionBtnRect(1, 0);
    const SDL_Rect btnBind = cmdActionBtnRect(2, 0);
    const SDL_Rect btnSpeed = cmdActionBtnRect(3, 0);

    if (input.touchJustPressed) {
        if (hitRect(tx, ty, btnMap)) { markPressed(kPressIdMap); out.openFullMap = true; return out; }
        if (hitRect(tx, ty, btnMenu)) { markPressed(kPressIdMenu); out.openMenu = true; return out; }
        if (hitRect(tx, ty, btnBind)) {
            markPressed(kPressIdBind);
            bindMode_ = !bindMode_;
            return out;
        }
        if (hitRect(tx, ty, btnSpeed)) {
            markPressed(kPressIdSpeed);
            out.toggleFastForward = true;
            return out;
        }

        if (bindMode_) {
            for (int b = 0; b < 3; ++b) {
                if (hitRect(tx, ty, bindPillRect(b, 0))) {
                    markPressed(kPressIdBindBase + b);
                    bindTarget_ = b;
                    return out;
                }
            }
        }

        for (int i = 0; i < 3; ++i) {
            if (hitRect(tx, ty, partyCardRect(i, 0))) {
                if (party && !party->members[static_cast<size_t>(i)].present) {
                    return out;
                }
                markPressed(kPressIdPartyBase + i);
                out.switchPartyIndex = i;
                return out;
            }
        }

        for (int i = 0; i < 6; ++i) {
            if (hitRect(tx, ty, skillBtnRect(i, 0))) {
                if (!bindMode_ && party && !party->slots[static_cast<size_t>(i)].occupied) {
                    return out;
                }
                markPressed(kPressIdSlotBase + i);
                if (bindMode_) {
                    out.assignBindTarget = bindTarget_;
                    out.assignBindSlot = i;
                } else {
                    out.castSlotIndex = i;
                }
                return out;
            }
        }
        if (hitRect(tx, ty, skillBtnRect(6, 0))) {
            markPressed(kPressIdSlotBase + 6);
            out.togglePage = true;
            return out;
        }
        SDL_Rect slBtn = skillBtnRect(7, 0);
        if (hitRect(tx, ty, slBtn)) {
            for (int s = 0; s < 4; ++s) {
                if (hitRect(tx, ty, deckSlotRect(s, 0))) {
                    markPressed(kPressIdSaveSlotBase + s);
                    deleteConfirmSlot_ = -1;
                    out.selectSaveSlot = s;
                    return out;
                }
            }
            if (hitRect(tx, ty, deckSaveRect(0))) {
                markPressed(kPressIdSave);
                deleteConfirmSlot_ = -1;
                out.quickSave = true;
            } else if (hitRect(tx, ty, deckLoadRect(0))) {
                markPressed(kPressIdLoad);
                deleteConfirmSlot_ = -1;
                out.quickLoad = true;
            } else if (hitRect(tx, ty, deckDelRect(0))) {
                handleDeleteTap(kPressIdDel);
            }
            return out;
        }
    }

    if (input.touchJustPressed && map.width > 0 && map.height > 0) {
        const SDL_Rect mmArea{24, 52, 472, 304};
        if (hitRect(tx, ty, mmArea)) {
            int mmX = 0, mmY = 0, scale = 1;
            computeMinimapOrigin(map, 0, mmX, mmY, scale);
            int tileX = std::clamp((tx - mmX) / scale, 0, map.width - 1);
            int tileY = std::clamp((ty - mmY) / scale, 0, map.height - 1);
            out.minimapMove = true;
            out.minimapWorldX = tileX * 16 + 8;
            out.minimapWorldY = tileY * 16 + 8;
        }
    }
    return out;
}

void HudBottom::renderStaticChrome(SDL_Renderer* ren, int oy) const {
    SDL_Rect bg{0, oy, 1024, 768};
    SDL_SetRenderDrawColor(ren, kColBg.r, kColBg.g, kColBg.b, 255);
    SDL_RenderFillRect(ren, &bg);

    // Subtle forged-leather horizontal grain across backdrop
    SDL_SetRenderDrawColor(ren, kColBg.r + 3, kColBg.g + 2, kColBg.b + 2, 255);
    for (int y = oy + 12; y < oy + 756; y += 6) {
        SDL_RenderDrawLine(ren, 12, y, 1011, y);
    }

    SDL_Rect outerTrim{8, oy + 8, 1008, 752};
    SDL_SetRenderDrawColor(ren, kColBrass.r, kColBrass.g, kColBrass.b, 255);
    SDL_RenderDrawRect(ren, &outerTrim);
    SDL_Rect innerTrim{10, oy + 10, 1004, 748};
    SDL_SetRenderDrawColor(ren, 74, 58, 40, 255);
    SDL_RenderDrawRect(ren, &innerTrim);

    // Ornate Carnia gold corner filigree clasps
    constexpr int kArm = 16;
    SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
    SDL_Rect c1{8, oy + 8, kArm, 2}; SDL_RenderFillRect(ren, &c1);
    SDL_Rect c2{8, oy + 8, 2, kArm}; SDL_RenderFillRect(ren, &c2);
    SDL_Rect c3{1016 - kArm, oy + 8, kArm, 2}; SDL_RenderFillRect(ren, &c3);
    SDL_Rect c4{1014, oy + 8, 2, kArm}; SDL_RenderFillRect(ren, &c4);
    SDL_Rect c5{8, oy + 758, kArm, 2}; SDL_RenderFillRect(ren, &c5);
    SDL_Rect c6{8, oy + 760 - kArm, 2, kArm}; SDL_RenderFillRect(ren, &c6);
    SDL_Rect c7{1016 - kArm, oy + 758, kArm, 2}; SDL_RenderFillRect(ren, &c7);
    SDL_Rect c8{1014, oy + 760 - kArm, 2, kArm}; SDL_RenderFillRect(ren, &c8);
    SDL_SetRenderDrawColor(ren, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b, 255);
    SDL_Rect s1{8, oy + 8, 2, 2}; SDL_RenderFillRect(ren, &s1);
    SDL_Rect s2{1014, oy + 8, 2, 2}; SDL_RenderFillRect(ren, &s2);
    SDL_Rect s3{8, oy + 758, 2, 2}; SDL_RenderFillRect(ren, &s3);
    SDL_Rect s4{1014, oy + 758, 2, 2}; SDL_RenderFillRect(ren, &s4);
}

bool HudBottom::ensureStaticChromeCache(SDL_Renderer* ren) const {
    if (bgCacheTex_ && bgCacheRen_ == ren && bgCacheReady_) {
        return true;
    }
    SDL_RendererInfo info{};
    if (SDL_GetRendererInfo(ren, &info) != 0 || (info.flags & SDL_RENDERER_TARGETTEXTURE) == 0) {
        return false;
    }
    if (bgCacheRen_ != ren && bgCacheTex_) {
        SDL_DestroyTexture(bgCacheTex_);
        bgCacheTex_ = nullptr;
    }
    if (!bgCacheTex_) {
        bgCacheTex_ = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, 1024, 768);
        if (!bgCacheTex_) return false;
        bgCacheRen_ = ren;
    }
    SDL_Texture* prevTarget = SDL_GetRenderTarget(ren);
    if (SDL_SetRenderTarget(ren, bgCacheTex_) != 0) {
        return false;
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    renderStaticChrome(ren, 0);
    SDL_SetRenderTarget(ren, prevTarget);
    bgCacheReady_ = true;
    return true;
}

void HudBottom::render(SDL_Renderer* ren,
                       TileRenderer& tileRenderer, const MapData& map,
                       const LivePartyState& party, const GameUiSnapshot& uiSnap,
                       const ButtonSkillBindings& bindings,
                       BottomScreenMode mode, int ffSpeed, bool dualWindow,
                       const std::string& statusToast, const UiAssets* uiAssets,
                       int activeSaveSlot, const std::array<bool, 4>& slotExists,
                       bool isSkillEquip, bool inPauseMenu, bool screensSwapped) const {
    if (!ren) return;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    const int oy = dualWindow ? 0 : 768;
    const int safeSlot = std::clamp(activeSaveSlot, 0, 3);
    const bool delArmed = (deleteConfirmSlot_ == safeSlot);
    const char* delLabel = delArmed ? "Sure?" : "Del";
    const RgbaColor delFill = delArmed ? RgbaColor{128, 36, 36, 255} : RgbaColor{74, 34, 34, 255};

    if (oy == 0 && ensureStaticChromeCache(ren)) {
        SDL_Rect dst{0, 0, 1024, 768};
        SDL_RenderCopy(ren, bgCacheTex_, nullptr, &dst);
    } else {
        renderStaticChrome(ren, oy);
    }

    auto drawSwappedPill = [&]() {
        if (!screensSwapped) return;
        SDL_Rect pill{818, oy + 12, 186, 28};
        drawBevelFrame(ren, pill, kColHover, true, false, false);
        BitmapText::drawCenteredShadowed(ren, pill.x + pill.w / 2, pill.y + 7, 2,
                                         "R2: Swap Back", kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
    };

    auto drawButton = [&](int id, const SDL_Rect& r, const char* lbl,
                          RgbaColor baseFill, bool active = false, int scale = 2) {
        bool pressed = (pressedId_ == id);
        RgbaColor fill = pressed ? kColPressed : baseFill;
        drawBevelFrame(ren, r, fill, active, pressed, false);
        RgbaColor ink = (pressed || active) ? kColGoldHi : kColText;
        BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + (r.h - 8 * scale) / 2, scale,
                                         lbl, ink.r, ink.g, ink.b);
    };

    if (mode == BottomScreenMode::CutsceneDeck) {
        SDL_Rect hdr{48, oy + 44, 928, 96};
        drawBevelFrame(ren, hdr, kColSurface, false, false, true);
        BitmapText::drawCenteredShadowed(ren, 512, oy + 62, 3, "Story & Cutscene",
                                         kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
        BitmapText::drawCenteredShadowed(ren, 512, oy + 106, 2,
                                         "Watch cutscene on top screen. Tap Skip Cutscene below to skip.",
                                         kColMuted.r, kColMuted.g, kColMuted.b);

        // Next Dialog
        {
            SDL_Rect r{48, oy + 188, 444, 156};
            bool pressed = (pressedId_ == kPressIdCutNext);
            drawBevelFrame(ren, r, pressed ? kColPressed : kColElevated, false, pressed, true);
            BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 44, 3, "Next Dialog",
                                             kColText.r, kColText.g, kColText.b);
            BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 92, 2, "Advance text (A)",
                                             kColMuted.r, kColMuted.g, kColMuted.b);
        }

        // Skip Cutscene (only touch-triggered skip)
        {
            SDL_Rect r{532, oy + 188, 444, 156};
            bool pressed = (pressedId_ == kPressIdCutSkip);
            drawBevelFrame(ren, r, pressed ? kColPressed : kColHover, true, pressed, true);
            BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 44, 3, "Skip Cutscene",
                                             kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
            BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 92, 2, "Skip scene now",
                                             kColGold.r, kColGold.g, kColGold.b);
        }

        char spdLbl[24];
        std::snprintf(spdLbl, sizeof(spdLbl), "Speed: %dx", std::clamp(ffSpeed, 1, 3));
        drawButton(kPressIdCutSpeed, {48, oy + 392, 444, 108}, spdLbl,
                   ffSpeed > 1 ? kColHover : kColElevated, ffSpeed > 1, 3);
        for (int s = 0; s < 4; ++s) {
            drawSlotPill(ren, cutsceneSlotRect(s, oy), s, s == safeSlot,
                         slotExists[static_cast<size_t>(s)], pressedId_ == kPressIdSaveSlotBase + s);
        }
        drawButton(kPressIdCutSave, {520, oy + 444, 146, 56}, "Save", {38, 60, 44, 255}, false, 2);
        drawButton(kPressIdCutLoad, {674, oy + 444, 146, 56}, "Load", {62, 48, 30, 255}, false, 2);
        drawButton(kPressIdCutDel, {828, oy + 444, 148, 56}, delLabel, delFill, delArmed, 2);

        SDL_Rect legend{48, oy + 548, 928, 70};
        drawBevelFrame(ren, legend, kColHudHdr, false, false, false);
        BitmapText::drawCenteredShadowed(ren, 512, legend.y + 26, 2,
                                         "Controls:   A = Next Dialog   Skip = Button Above   SELECT+R1 = Speed",
                                         kColMuted.r, kColMuted.g, kColMuted.b);

        if (!statusToast.empty()) {
            SDL_Rect ribbon{292, oy + 650, 440, 36};
            drawBevelFrame(ren, ribbon, kColHudHdr, true, false);
            BitmapText::drawCenteredShadowed(ren, 512, ribbon.y + 10, 2, statusToast,
                                             kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
        }
        drawSwappedPill();
        return;
    }

    if (mode == BottomScreenMode::MenuDeck) {
        if (inPauseMenu) {
            static constexpr const char* kTabNames[6] = {"Status", "Equip", "Skill", "Party", "Quest", "System"};
            for (int t = 0; t < 6; ++t) {
                bool activeTab = (t == 2 && (isSkillEquip || uiSnap.inSkillEquip)) ||
                                 (uiSnap.gameState == 3 + t);
                drawButton(kPressIdMenuTabBase + t, menuTabRect(t, oy), kTabNames[t],
                           activeTab ? kColHover : kColElevated, activeTab, 2);
            }
            drawButton(kPressIdMenuResume, {848, oy + 16, 152, 58}, "Resume", {40, 56, 40, 255}, false, 2);

            SDL_Rect leftPanel{24, oy + 88, 536, 580};
            drawBevelFrame(ren, leftPanel, kColSurface, false, false, true);
            std::string learnedHdr = (selectedSkillIdx_ >= 0)
                                         ? std::string("Tap Slot 1-6 on Right to Bind")
                                         : (party.menuCharName.empty() ? std::string("Learned Skills (Tap to Select)")
                                                                       : party.menuCharName + " - Learned Skills");
            if (learnedHdr.size() > 40) learnedHdr = learnedHdr.substr(0, 40);
            BitmapText::drawShadowed(ren, 38, oy + 102, 2, learnedHdr,
                                     kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);

            for (int i = 0; i < 8; ++i) {
                const LearnedSkillInfo& ls = party.learnedSkills[static_cast<size_t>(i)];
                SDL_Rect card = learnedSkillRect(i, oy);
                bool sel = (i == selectedSkillIdx_);
                bool pressed = (pressedId_ == kPressIdLearnedBase + i);
                drawBevelFrame(ren, card, pressed ? kColPressed : (sel ? kColHover : kColElevated),
                               sel, pressed, false);
                SDL_Rect iconWell{card.x + (card.w - 64) / 2, card.y + 16, 64, 64};
                SDL_SetRenderDrawColor(ren, kColSocket.r, kColSocket.g, kColSocket.b, 255);
                SDL_RenderFillRect(ren, &iconWell);
                if (ls.learned) {
                    if (uiAssets && ls.iconAtlasIdx >= 0) {
                        uiAssets->drawSkillIconByIndex(ren, ls.iconAtlasIdx, iconWell, false);
                    }
                    drawWrappedLabelCentered(ren, card.x + card.w / 2, card.y + 96, 15,
                                             ls.name, kColText.r, kColText.g, kColText.b);
                    char lvBuf[16];
                    std::snprintf(lvBuf, sizeof(lvBuf), "Lv.%u", static_cast<unsigned>(ls.level));
                    BitmapText::drawCenteredShadowed(ren, card.x + card.w / 2, card.y + 138, 1,
                                                     lvBuf, kColGold.r, kColGold.g, kColGold.b);
                } else {
                    BitmapText::drawCenteredShadowed(ren, card.x + card.w / 2, card.y + 112, 1,
                                                     "Locked", kColDimText.r, kColDimText.g, kColDimText.b);
                }
            }

            SDL_Rect rightPanel{576, oy + 88, 424, 580};
            drawBevelFrame(ren, rightPanel, kColSurface, false, false, true);
            BitmapText::drawShadowed(ren, 592, oy + 102, 2, "Skill Bar",
                                     kColGold.r, kColGold.g, kColGold.b);
            drawButton(kPressIdMenuPage, {872, oy + 96, 116, 36},
                       party.shortcutPage >= 6 ? "Page B" : "Page A", kColElevated, false, 2);

            for (int i = 0; i < 6; ++i) {
                const LiveShortcutSlot& sl = party.slots[static_cast<size_t>(i)];
                SDL_Rect card = menuSkillSlotRect(i, oy);
                bool pressed = (pressedId_ == kPressIdMenuSlotBase + i);
                bool highlight = (selectedSkillIdx_ >= 0);
                drawBevelFrame(ren, card, pressed ? kColPressed : (highlight ? kColHover : kColElevated),
                               highlight, pressed, false);

                char numBuf[8];
                std::snprintf(numBuf, sizeof(numBuf), "S%d", i + 1);
                BitmapText::drawShadowed(ren, card.x + 8, card.y + 8, 1, numBuf,
                                         kColMuted.r, kColMuted.g, kColMuted.b);

                SDL_Rect iconWell{card.x + (card.w - 64) / 2, card.y + 28, 64, 64};
                SDL_SetRenderDrawColor(ren, kColSocket.r, kColSocket.g, kColSocket.b, 255);
                SDL_RenderFillRect(ren, &iconWell);
                if (sl.occupied) {
                    const bool iconDimmed = (sl.kind == 2u && sl.itemCount == 0);
                    if (uiAssets && sl.iconAtlasIdx >= 0) {
                        if (sl.kind == 1u) uiAssets->drawSkillIconByIndex(ren, sl.iconAtlasIdx, iconWell, false);
                        else uiAssets->drawItemIcon(ren, sl.iconAtlasIdx, iconWell, iconDimmed);
                    }
                    if (sl.kind == 2u && sl.itemCount >= 0) {
                        drawItemCountBadge(ren, iconWell, sl.itemCount);
                    }
                    drawWrappedLabelCentered(ren, card.x + card.w / 2, card.y + 106, 15,
                                             sl.label, kColText.r, kColText.g, kColText.b);
                } else {
                    BitmapText::drawCenteredShadowed(ren, card.x + card.w / 2, card.y + 114, 1,
                                                     "Empty", kColDimText.r, kColDimText.g, kColDimText.b);
                }
                const char* bindTag = (bindings.slotForX == i) ? "X" :
                                      (bindings.slotForY == i) ? "Y" :
                                      (bindings.slotForR2 == i) ? "L1" : "";
                if (bindTag[0] != '\0') {
                    BitmapText::drawCenteredShadowed(ren, card.x + card.w / 2, card.y + 178, 2,
                                                     bindTag, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
                }
            }

            SDL_Rect sep{0, oy + 682, 1024, 2};
            SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
            SDL_RenderFillRect(ren, &sep);

            SDL_Rect dock{0, oy + 684, 1024, 84};
            SDL_SetRenderDrawColor(ren, kColHudHdr.r, kColHudHdr.g, kColHudHdr.b, 255);
            SDL_RenderFillRect(ren, &dock);

            drawButton(kPressIdMenuOk, {16, oy + 689, 118, 70}, "OK (A)", kColHover, true);
            drawButton(kPressIdMenuBack, {142, oy + 689, 118, 70}, "Back", {56, 36, 34, 255});
            for (int s = 0; s < 4; ++s) {
                drawSlotPill(ren, pauseDockSlotRect(s, oy), s, s == safeSlot,
                             slotExists[static_cast<size_t>(s)], pressedId_ == kPressIdSaveSlotBase + s);
            }
            drawButton(kPressIdMenuSave, {532, oy + 689, 154, 70}, "Save", {38, 60, 44, 255});
            drawButton(kPressIdMenuLoad, {694, oy + 689, 154, 70}, "Load", {62, 48, 30, 255});
            drawButton(kPressIdMenuDel, {856, oy + 689, 152, 70}, delLabel, delFill, delArmed);
        } else {
            SDL_Rect hdr{48, oy + 44, 928, 96};
            drawBevelFrame(ren, hdr, kColSurface, false, false, true);
            BitmapText::drawCenteredShadowed(ren, 512, oy + 62, 3, "Inotia 3 Console Deck",
                                             kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
            BitmapText::drawCenteredShadowed(ren, 512, oy + 106, 2,
                                             uiSnap.popupActive
                                                 ? "Confirm or Cancel the dialog on the top screen (A / B)."
                                                 : "Use D-Pad or Analog on top screen, or tap actions below.",
                                             kColMuted.r, kColMuted.g, kColMuted.b);

            {
                SDL_Rect r{48, oy + 188, 444, 156};
                bool pressed = (pressedId_ == kPressIdCutNext);
                drawBevelFrame(ren, r, pressed ? kColPressed : kColHover, true, pressed, true);
                BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 44, 3, "Confirm (A)",
                                                 kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
                BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 92, 2, "Select highlighted option",
                                                 kColText.r, kColText.g, kColText.b);
            }
            {
                SDL_Rect r{532, oy + 188, 444, 156};
                bool pressed = (pressedId_ == kPressIdMenuBack);
                drawBevelFrame(ren, r, pressed ? kColPressed : kColElevated, false, pressed, true);
                BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 44, 3, "Back (B)",
                                                 kColText.r, kColText.g, kColText.b);
                BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 92, 2, "Return or close popup",
                                                 kColMuted.r, kColMuted.g, kColMuted.b);
            }

            char spdLbl[24];
            std::snprintf(spdLbl, sizeof(spdLbl), "Speed: %dx", std::clamp(ffSpeed, 1, 3));
            drawButton(kPressIdCutSpeed, {48, oy + 392, 444, 108}, spdLbl,
                       ffSpeed > 1 ? kColHover : kColElevated, ffSpeed > 1, 3);
            for (int s = 0; s < 4; ++s) {
                drawSlotPill(ren, cutsceneSlotRect(s, oy), s, s == safeSlot,
                             slotExists[static_cast<size_t>(s)], pressedId_ == kPressIdSaveSlotBase + s);
            }
            drawButton(kPressIdCutSave, {520, oy + 444, 146, 56}, "Save", {38, 60, 44, 255}, false, 2);
            drawButton(kPressIdCutLoad, {674, oy + 444, 146, 56}, "Load", {62, 48, 30, 255}, false, 2);
            drawButton(kPressIdCutDel, {828, oy + 444, 148, 56}, delLabel, delFill, delArmed, 2);

            SDL_Rect legend{48, oy + 548, 928, 70};
            drawBevelFrame(ren, legend, kColHudHdr, false, false, false);
            BitmapText::drawCenteredShadowed(ren, 512, legend.y + 26, 2,
                                             "Controls:   D-Pad = Cursor   A = Confirm   B = Back   SELECT+R1 = Speed",
                                             kColMuted.r, kColMuted.g, kColMuted.b);
        }

        if (!statusToast.empty()) {
            SDL_Rect ribbon{292, oy + 638, 440, 34};
            drawBevelFrame(ren, ribbon, kColHudHdr, true, false);
            BitmapText::drawCenteredShadowed(ren, 512, ribbon.y + 9, 2, statusToast,
                                             kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
        }
        drawSwappedPill();
        return;
    }

    // === COMMAND DECK ===
    SDL_Rect z1{24, oy + 16, 472, 340};
    drawBevelFrame(ren, z1, kColSurface, false, false, true);

    SDL_Rect hdrStrip{z1.x + 2, z1.y + 2, z1.w - 4, 34};
    SDL_SetRenderDrawColor(ren, kColHudHdr.r, kColHudHdr.g, kColHudHdr.b, 255);
    SDL_RenderFillRect(ren, &hdrStrip);
    SDL_SetRenderDrawColor(ren, 74, 62, 48, 255);
    SDL_RenderDrawLine(ren, hdrStrip.x, hdrStrip.y + hdrStrip.h, hdrStrip.x + hdrStrip.w, hdrStrip.y + hdrStrip.h);

    char mapHdr[64];
    std::string shortMap = party.mapName.size() > 26 ? party.mapName.substr(0, 26) : party.mapName;
    if (shortMap.empty()) shortMap = "Carnia Frontier";
    std::snprintf(mapHdr, sizeof(mapHdr), "M%d  %s", std::max(0, party.mapId), shortMap.c_str());
    BitmapText::drawShadowed(ren, 38, oy + 26, 2, mapHdr, kColGold.r, kColGold.g, kColGold.b);

    SDL_Rect mmWell{z1.x + 4, oy + 53, z1.w - 8, 300};
    SDL_SetRenderDrawColor(ren, kColSocket.r, kColSocket.g, kColSocket.b, 255);
    SDL_RenderFillRect(ren, &mmWell);

    if (map.width > 0 && map.height > 0) {
        int mmX = 0, mmY = 0, mmScale = 1;
        computeMinimapOrigin(map, oy, mmX, mmY, mmScale);
        SDL_Rect mmClip{mmWell.x + 1, mmWell.y + 1, mmWell.w - 2, mmWell.h - 2};
        SDL_RenderSetClipRect(ren, &mmClip);
        const auto& leader = party.members[static_cast<size_t>(party.activeIndex)];
        tileRenderer.renderMinimapBottom(ren, map, mmX, mmY, mmScale,
                                         party.camX, party.camY, 480, 320,
                                         leader.worldX / 16, leader.worldY / 16, true);
        for (int i = 0; i < 3; ++i) {
            if (i == party.activeIndex || !party.members[static_cast<size_t>(i)].present) continue;
            int mx = mmX + (party.members[static_cast<size_t>(i)].worldX / 16) * mmScale;
            int my = mmY + (party.members[static_cast<size_t>(i)].worldY / 16) * mmScale;
            int msz = std::max(4, mmScale);
            SDL_Rect mRim{mx - 1, my - 1, msz + 2, msz + 2};
            SDL_SetRenderDrawColor(ren, 16, 28, 18, 255);
            SDL_RenderFillRect(ren, &mRim);
            SDL_Rect pr{mx, my, msz, msz};
            SDL_SetRenderDrawColor(ren, 128, 232, 152, 255);
            SDL_RenderFillRect(ren, &pr);
        }
        SDL_RenderSetClipRect(ren, nullptr);
    } else {
        BitmapText::drawCenteredShadowed(ren, z1.x + z1.w / 2, oy + 195, 2,
                                         "Exploring Map...", kColMuted.r, kColMuted.g, kColMuted.b);
    }

    char ffBtn[8];
    std::snprintf(ffBtn, sizeof(ffBtn), "%dx", std::clamp(ffSpeed, 1, 3));
    drawButton(kPressIdMap, cmdActionBtnRect(0, oy), "Map", kColElevated);
    drawButton(kPressIdMenu, cmdActionBtnRect(1, oy), "Menu", kColElevated);
    drawButton(kPressIdBind, cmdActionBtnRect(2, oy),
               bindMode_ ? "Done" : "Bind", bindMode_ ? kColHover : kColElevated, bindMode_);
    drawButton(kPressIdSpeed, cmdActionBtnRect(3, oy),
               ffBtn, ffSpeed > 1 ? kColHover : kColElevated, ffSpeed > 1);

    // Zone 2: Party Roster Cards
    BitmapText::drawShadowed(ren, 522, oy + 18, 2, "Party", kColGold.r, kColGold.g, kColGold.b);
    if (!screensSwapped) {
        std::string hint = "Tap or L2";
        BitmapText::drawShadowed(ren, 998 - BitmapText::measureWidth(hint, 2), oy + 20, 2,
                                 hint, kColMuted.r, kColMuted.g, kColMuted.b);
    }

    for (int i = 0; i < 3; ++i) {
        const LivePartyMember& m = party.members[static_cast<size_t>(i)];
        bool active = (i == party.activeIndex) && m.present;
        bool pressed = (pressedId_ == kPressIdPartyBase + i);
        bool critical = m.present && m.maxHp > 0 && (m.hp * 4 < m.maxHp);
        SDL_Rect card = partyCardRect(i, oy);

        RgbaColor cardFill = pressed ? kColPressed : (active ? kColHover : kColSurface);
        drawBevelFrame(ren, card, cardFill, active, pressed, false);

        if (critical && critBlinkOn_) {
            SDL_SetRenderDrawColor(ren, kColDanger.r, kColDanger.g, kColDanger.b, 255);
            SDL_Rect critRim{card.x + 2, card.y + 2, card.w - 4, card.h - 4};
            SDL_RenderDrawRect(ren, &critRim);
        }

        if (!m.present) {
            BitmapText::drawCenteredShadowed(ren, card.x + card.w / 2, card.y + 44, 2,
                                             "Empty Mercenary Slot", kColDimText.r, kColDimText.g, kColDimText.b);
            continue;
        }

        SDL_Rect pWell{card.x + 12, card.y + 12, 66, 78};
        drawBevelFrame(ren, pWell, kColSocket, active, false, false);
        SDL_Rect pDst{pWell.x + 3, pWell.y + 3, 60, 72};
        if (!(uiAssets && uiAssets->drawMiniPortrait(ren, m.portraitIdx, active, pDst))) {
            SDL_SetRenderDrawColor(ren, active ? 132 : 76, active ? 96 : 64, 48, 255);
            SDL_RenderFillRect(ren, &pDst);
            BitmapText::drawCenteredShadowed(ren, pDst.x + pDst.w / 2, pDst.y + 28, 3,
                                             m.name.substr(0, 1), kColText.r, kColText.g, kColText.b);
        }

        const int rx = card.x + 90;
        char lvTxt[16];
        std::snprintf(lvTxt, sizeof(lvTxt), "Lv.%d", std::max(1, m.level));
        const int lvW = BitmapText::measureWidth(lvTxt, 2) + 12;
        const int lvX = card.x + card.w - (active ? 104 : 12) - lvW;

        std::string dispName = m.name;
        const int maxNameW = std::max(48, lvX - rx - 8);
        while (!dispName.empty() && BitmapText::measureWidth(dispName, 2) > maxNameW) {
            dispName.pop_back();
        }
        BitmapText::drawShadowed(ren, rx, card.y + 11, 2, dispName,
                                 active ? kColGoldHi.r : kColText.r,
                                 active ? kColGoldHi.g : kColText.g,
                                 active ? kColGoldHi.b : kColText.b);

        SDL_Rect lvPill{lvX, card.y + 9, lvW, 20};
        SDL_SetRenderDrawColor(ren, 36, 26, 16, 255);
        SDL_RenderFillRect(ren, &lvPill);
        SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
        SDL_RenderDrawRect(ren, &lvPill);
        BitmapText::drawCenteredShadowed(ren, lvPill.x + lvPill.w / 2, lvPill.y + 3, 2,
                                         lvTxt, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);

        if (active) {
            SDL_Rect leadPill{card.x + card.w - 98, card.y + 9, 86, 20};
            SDL_SetRenderDrawColor(ren, 58, 44, 22, 255);
            SDL_RenderFillRect(ren, &leadPill);
            SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
            SDL_RenderDrawRect(ren, &leadPill);
            BitmapText::drawCenteredShadowed(ren, leadPill.x + leadPill.w / 2, leadPill.y + 3, 2,
                                             "Leader", kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
        }

        const int barW = 194;
        SDL_Rect hpBg{rx, card.y + 35, barW, 17};
        SDL_SetRenderDrawColor(ren, 40, 16, 16, 255);
        SDL_RenderFillRect(ren, &hpBg);
        int hpW = std::clamp((barW * m.hp) / std::max(1, m.maxHp), 0, barW);
        if (hpW > 0) {
            SDL_Rect hpFill{rx, card.y + 35, hpW, 17};
            SDL_SetRenderDrawColor(ren, critical ? 232 : 196, critical ? 54 : 52, critical ? 54 : 48, 255);
            SDL_RenderFillRect(ren, &hpFill);
            SDL_Rect hpHi{rx, card.y + 36, hpW, 2};
            SDL_SetRenderDrawColor(ren, 245, 118, 108, 255);
            SDL_RenderFillRect(ren, &hpHi);
        }
        SDL_SetRenderDrawColor(ren, 92, 72, 58, 255);
        SDL_RenderDrawRect(ren, &hpBg);
        char hpTxt[32];
        std::snprintf(hpTxt, sizeof(hpTxt), "HP %d/%d", m.hp, m.maxHp);
        if (std::strlen(hpTxt) > 14) {
            std::snprintf(hpTxt, sizeof(hpTxt), "%d/%d", m.hp, m.maxHp);
        }
        BitmapText::drawShadowed(ren, rx + barW + 10, card.y + 36, 2, hpTxt,
                                 critical ? kColDanger.r : kColText.r,
                                 critical ? kColDanger.g : kColText.g,
                                 critical ? kColDanger.b : kColText.b);

        SDL_Rect mpBg{rx, card.y + 56, barW, 15};
        SDL_SetRenderDrawColor(ren, 16, 24, 44, 255);
        SDL_RenderFillRect(ren, &mpBg);
        int mpW = std::clamp((barW * m.mp) / std::max(1, m.maxMp), 0, barW);
        if (mpW > 0) {
            SDL_Rect mpFill{rx, card.y + 56, mpW, 15};
            SDL_SetRenderDrawColor(ren, 58, 122, 212, 255);
            SDL_RenderFillRect(ren, &mpFill);
            SDL_Rect mpHi{rx, card.y + 57, mpW, 2};
            SDL_SetRenderDrawColor(ren, 120, 178, 248, 255);
            SDL_RenderFillRect(ren, &mpHi);
        }
        SDL_SetRenderDrawColor(ren, 74, 82, 102, 255);
        SDL_RenderDrawRect(ren, &mpBg);
        char mpTxt[32];
        std::snprintf(mpTxt, sizeof(mpTxt), "MP %d/%d", m.mp, m.maxMp);
        if (std::strlen(mpTxt) > 14) {
            std::snprintf(mpTxt, sizeof(mpTxt), "%d/%d", m.mp, m.maxMp);
        }
        BitmapText::drawShadowed(ren, rx + barW + 10, card.y + 56, 2, mpTxt, 188, 218, 250);

        SDL_Rect expBg{rx, card.y + 76, barW, 14};
        SDL_SetRenderDrawColor(ren, 34, 24, 12, 255);
        SDL_RenderFillRect(ren, &expBg);
        int expInnerW = barW - 2;
        int expW = 0;
        if (m.nextExp > 0u) {
            expW = static_cast<int>((static_cast<uint64_t>(m.exp) * static_cast<uint64_t>(expInnerW)) / m.nextExp);
        } else if (m.expPercent >= 100) {
            expW = expInnerW;
        }
        expW = std::clamp(expW, 0, expInnerW);
        if (expW > 0) {
            SDL_Rect expFill{rx + 1, card.y + 77, expW, 12};
            SDL_SetRenderDrawColor(ren, 217, 155, 38, 255);
            SDL_RenderFillRect(ren, &expFill);
            SDL_Rect expHi{rx + 1, card.y + 77, expW, 2};
            SDL_SetRenderDrawColor(ren, 248, 214, 108, 255);
            SDL_RenderFillRect(ren, &expHi);
            SDL_Rect expLo{rx + 1, card.y + 87, expW, 2};
            SDL_SetRenderDrawColor(ren, 142, 94, 18, 255);
            SDL_RenderFillRect(ren, &expLo);
        }
        SDL_SetRenderDrawColor(ren, 42, 32, 24, 255);
        for (int q = 1; q <= 3; ++q) {
            int qx = rx + (barW * q) / 4;
            SDL_RenderDrawLine(ren, qx, card.y + 77, qx, card.y + 88);
        }
        SDL_SetRenderDrawColor(ren, kColBrass.r, kColBrass.g, kColBrass.b, 255);
        SDL_RenderDrawRect(ren, &expBg);
        char expTxt[24];
        if (m.nextExp == 0u && m.level > 0) {
            std::snprintf(expTxt, sizeof(expTxt), "EXP MAX");
        } else {
            std::snprintf(expTxt, sizeof(expTxt), "EXP %d%%", std::clamp(m.expPercent, 0, 100));
        }
        BitmapText::drawShadowed(ren, rx + barW + 10, card.y + 76, 2, expTxt, 242, 210, 139);
    }

    if (bindMode_) {
        static const char* kBtnNames[3] = {"X Btn", "Y Btn", "L1 Btn"};
        for (int b = 0; b < 3; ++b) {
            bool sel = (bindTarget_ == b);
            drawButton(kPressIdBindBase + b, bindPillRect(b, oy), kBtnNames[b],
                       sel ? kColHover : kColElevated, sel);
        }
        BitmapText::drawCenteredShadowed(ren, 260, oy + 425, 2,
                                         "Tap Slot 1-6 to bind",
                                         kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
    } else if (!statusToast.empty()) {
        SDL_Rect toastBox{520, oy + 388, 480, 42};
        drawBevelFrame(ren, toastBox, kColHudHdr, true, false);
        BitmapText::drawCenteredShadowed(ren, toastBox.x + toastBox.w / 2, toastBox.y + 14, 2,
                                         statusToast, kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);
    }

    // Carved horizontal divider between Info/Party top half and Action Deck bottom half
    SDL_SetRenderDrawColor(ren, 54, 42, 30, 255);
    SDL_RenderDrawLine(ren, 24, oy + 438, 999, oy + 438);
    SDL_SetRenderDrawColor(ren, kColGold.r, kColGold.g, kColGold.b, 255);
    SDL_Rect midGem{509, oy + 435, 6, 6};
    SDL_RenderFillRect(ren, &midGem);

    // Zone 3: 6 Live Shortcut Cards + Page Toggle + Quick Save/Load
    for (int i = 0; i < 6; ++i) {
        const LiveShortcutSlot& slot = party.slots[static_cast<size_t>(i)];
        SDL_Rect r = skillBtnRect(i, oy);
        bool pressed = (pressedId_ == kPressIdSlotBase + i);

        RgbaColor cardFill = pressed ? kColPressed : kColSurface;
        drawBevelFrame(ren, r, cardFill, bindMode_, pressed, false);

        SDL_Rect socket{r.x + 12, r.y + 18, 68, 68};
        drawBevelFrame(ren, socket, kColSocket, false, false, false);

        bool drewIcon = false;
        SDL_Rect iconDst{socket.x + 6, socket.y + 6, 56, 56};
        const bool iconDimmed = (slot.kind == 2 && slot.itemCount == 0);
        if (slot.occupied && uiAssets && slot.iconAtlasIdx >= 0) {
            if (slot.kind == 1) {
                drewIcon = uiAssets->drawSkillIconByIndex(ren, slot.iconAtlasIdx, iconDst, false);
            } else {
                drewIcon = uiAssets->drawItemIcon(ren, slot.iconAtlasIdx, iconDst, iconDimmed);
            }
        }
        if (!drewIcon) {
            SDL_Rect emb{socket.x + 12, socket.y + 12, 44, 44};
            SDL_SetRenderDrawColor(ren, slot.occupied ? slot.colorR : 48,
                                   slot.occupied ? slot.colorG : 40,
                                   slot.occupied ? slot.colorB : 34, slot.occupied ? 190 : 90);
            SDL_RenderFillRect(ren, &emb);
            BitmapText::drawCenteredShadowed(ren, socket.x + 34, socket.y + 24, 3,
                                             std::to_string(i + 1), kColText.r, kColText.g, kColText.b);
        }
        drawCooldownOverlay(ren, iconDst, slot, 2);
        if (slot.occupied && slot.kind == 2 && slot.itemCount >= 0) {
            drawItemCountBadge(ren, socket, slot.itemCount);
        }

        SDL_Rect numChip{r.x + 10, r.y + 14, 22, 22};
        SDL_SetRenderDrawColor(ren, kColHudHdr.r, kColHudHdr.g, kColHudHdr.b, 255);
        SDL_RenderFillRect(ren, &numChip);
        SDL_SetRenderDrawColor(ren, kColBrass.r, kColBrass.g, kColBrass.b, 255);
        SDL_RenderDrawRect(ren, &numChip);
        BitmapText::drawCenteredShadowed(ren, numChip.x + 11, numChip.y + 4, 2,
                                         std::to_string(i + 1), kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);

        std::string line1 = slot.label;
        std::string line2;
        if (line1.size() > 11) {
            size_t sp = line1.rfind(' ', 11);
            size_t hy = line1.rfind('-', 10);
            if (sp != std::string::npos && sp > 2) {
                line2 = line1.substr(sp + 1);
                line1 = line1.substr(0, sp);
            } else if (hy != std::string::npos && hy > 2) {
                line2 = line1.substr(hy + 1);
                line1 = line1.substr(0, hy + 1);
            } else {
                line2 = line1.substr(11);
                line1 = line1.substr(0, 11);
            }
            if (line2.size() > 11) line2 = line2.substr(0, 11);
        }
        RgbaColor lblCol = slot.occupied ? kColText : kColDimText;
        BitmapText::drawShadowed(ren, r.x + 90, r.y + 22, 2, line1, lblCol.r, lblCol.g, lblCol.b);
        if (!line2.empty()) {
            BitmapText::drawShadowed(ren, r.x + 90, r.y + 44, 2, line2, kColMuted.r, kColMuted.g, kColMuted.b);
        }

        const char* catTxt = !slot.occupied ? "Empty"
                           : (slot.kind == 1 ? "Skill" : (slot.itemCount == 0 ? "Out" : "Item"));
        uint8_t cr = !slot.occupied ? kColDimText.r : (slot.kind == 1 ? kColGold.r : (slot.itemCount == 0 ? kColDanger.r : 138));
        uint8_t cg = !slot.occupied ? kColDimText.g : (slot.kind == 1 ? kColGold.g : (slot.itemCount == 0 ? kColDanger.g : 214));
        uint8_t cb = !slot.occupied ? kColDimText.b : (slot.kind == 1 ? kColGold.b : (slot.itemCount == 0 ? kColDanger.b : 122));
        BitmapText::drawShadowed(ren, r.x + 16, r.y + 102, 2, catTxt, cr, cg, cb);

        int keyRight = r.x + r.w - 10;
        if (bindings.slotForR2 == i) {
            drawKeycapTag(ren, keyRight, r.y + 98, "L1");
            keyRight -= 40;
        }
        if (bindings.slotForY == i) {
            drawKeycapTag(ren, keyRight, r.y + 98, "Y");
            keyRight -= 28;
        }
        if (bindings.slotForX == i) {
            drawKeycapTag(ren, keyRight, r.y + 98, "X");
        }
    }

    // Slot 6: Shortcut Page Toggle
    {
        SDL_Rect r = skillBtnRect(6, oy);
        bool pressed = (pressedId_ == kPressIdSlotBase + 6);
        bool pageB = (party.shortcutPage >= 6);
        drawBevelFrame(ren, r, pressed ? kColPressed : kColElevated, false, pressed, true);

        BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 24, 2, "Skill Set",
                                         kColMuted.r, kColMuted.g, kColMuted.b);
        BitmapText::drawCenteredShadowed(ren, r.x + r.w / 2, r.y + 52, 3,
                                         pageB ? "Page B" : "Page A",
                                         kColGoldHi.r, kColGoldHi.g, kColGoldHi.b);

        SDL_Rect pipA{r.x + r.w / 2 - 44, r.y + 96, 36, 12};
        SDL_Rect pipB{r.x + r.w / 2 + 8, r.y + 96, 36, 12};
        SDL_SetRenderDrawColor(ren, !pageB ? kColGold.r : 42, !pageB ? kColGold.g : 36, !pageB ? kColGold.b : 30, 255);
        SDL_RenderFillRect(ren, &pipA);
        SDL_SetRenderDrawColor(ren, pageB ? kColGold.r : 42, pageB ? kColGold.g : 36, pageB ? kColGold.b : 30, 255);
        SDL_RenderFillRect(ren, &pipB);
        SDL_SetRenderDrawColor(ren, kColBrass.r, kColBrass.g, kColBrass.b, 255);
        SDL_RenderDrawRect(ren, &pipA);
        SDL_RenderDrawRect(ren, &pipB);
    }

    // Slot 7: 4-Slot Quick Save Selector (top row S1..S4) + Save / Load (bottom row)
    {
        for (int s = 0; s < 4; ++s) {
            drawSlotPill(ren, deckSlotRect(s, oy), s, s == safeSlot,
                         slotExists[static_cast<size_t>(s)], pressedId_ == kPressIdSaveSlotBase + s);
        }
        drawButton(kPressIdSave, deckSaveRect(oy), "Save", {38, 60, 44, 255});
        drawButton(kPressIdLoad, deckLoadRect(oy), "Load", {62, 48, 30, 255});
        drawButton(kPressIdDel, deckDelRect(oy), delLabel, delFill, delArmed);
    }
    drawSwappedPill();
}

} // namespace inotia3
