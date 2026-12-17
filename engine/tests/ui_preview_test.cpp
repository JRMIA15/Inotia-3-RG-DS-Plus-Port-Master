#include "bitmap_text.hpp"
#include "game_database.hpp"
#include "hle_runtime.hpp"
#include "hud_bottom.hpp"
#include "party_system.hpp"
#include "tile_renderer.hpp"
#include "ui_assets.hpp"

#include <SDL.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool writeSurfacePpm(const std::string& path, SDL_Surface* surf) {
    if (!surf || !surf->pixels) return false;
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs << "P6\n" << surf->w << " " << surf->h << "\n255\n";
    const uint8_t* p = static_cast<const uint8_t*>(surf->pixels);
    for (int y = 0; y < surf->h; ++y) {
        const uint32_t* row = reinterpret_cast<const uint32_t*>(p + y * surf->pitch);
        for (int x = 0; x < surf->w; ++x) {
            uint32_t v = row[x]; // XRGB8888 host-endian
            uint8_t rgb[3] = {
                static_cast<uint8_t>((v >> 16) & 0xFFu),
                static_cast<uint8_t>((v >> 8) & 0xFFu),
                static_cast<uint8_t>(v & 0xFFu)
            };
            ofs.write(reinterpret_cast<const char*>(rgb), 3);
        }
    }
    return static_cast<bool>(ofs);
}

void blitRgbaToXrgb(const uint8_t* srcRgba, int srcW, int srcH, SDL_Surface* dstSurf) {
    uint8_t* dp = static_cast<uint8_t*>(dstSurf->pixels);
    for (int y = 0; y < dstSurf->h && y < srcH; ++y) {
        const uint8_t* sr = srcRgba + static_cast<size_t>(y) * static_cast<size_t>(srcW) * 4u;
        uint32_t* dr = reinterpret_cast<uint32_t*>(dp + static_cast<size_t>(y) * dstSurf->pitch);
        for (int x = 0; x < dstSurf->w && x < srcW; ++x) {
            dr[x] = (static_cast<uint32_t>(sr[x * 4 + 0]) << 16) |
                    (static_cast<uint32_t>(sr[x * 4 + 1]) << 8) |
                    static_cast<uint32_t>(sr[x * 4 + 2]);
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    using namespace inotia3;

    if (argc < 4) {
        std::cerr << "Usage: inotia3_ui_preview <hle_dir> <game_res_dir> <out_dir>\n";
        return 2;
    }
    std::string hleDir = argv[1];
    std::string resDir = argv[2];
    std::string outDir = argv[3];
    std::filesystem::create_directories(outDir);

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }

    Inotia3HleRuntime rt;
    HleRuntimeConfig cfg;
    cfg.hleDir = hleDir;
    cfg.saveDir = outDir + "/saves_ui";
    cfg.width = 480;
    cfg.height = 320;
    cfg.hookOptions.nativeLayoutPreset = NativeLayoutPreset::RgdsClean;
    cfg.hookOptions.nativeHudVisibility = NativeHudVisibility::HideAll;

    std::string err;
    if (!rt.init(cfg, &err)) {
        std::cerr << "HLE init failed: " << err << "\n";
        SDL_Quit();
        return 1;
    }
    rt.boot(480, 320);

    auto tap = [&](int x, int y, int frames) {
        rt.queueTouchEvent("down", x, y);
        rt.tickFrame(50.0);
        rt.queueTouchEvent("up", x, y);
        for (int i = 0; i < frames; ++i) rt.tickFrame(50.0);
    };

    for (int i = 0; i < 150; ++i) rt.tickFrame(50.0);
    tap(240, 200, 140);
    tap(240, 260, 100);
    tap(240, 142, 40);
    tap(240, 89, 40);
    tap(68, 270, 15);
    tap(240, 211, 40);
    tap(449, 17, 40);
    for (int k = 0; k < 20; ++k) {
        if (rt.readGameUiSnapshot().inGameplayField) break;
        tap(449, 17, 15);
        tap(240, 160, 15);
    }

    // Put real skills (kind=1) & potions (kind=2) matching libgame.so PLAYER_PutShortcut layout!
    uint32_t symBar = rt.hooks->sym("PLAYER_ShortcutBar");
    if (symBar) {
        // Slot 0: skill actId=14 (Raging Charge), skillicon idx=0
        rt.cpu->writeU8(symBar + 0u * 12u, 1u);
        rt.cpu->writeU16(symBar + 0u * 12u + 4u, 14u);
        rt.cpu->writeU16(symBar + 0u * 12u + 6u, 0u);
        // Slot 1: skill actId=15 (Blood-thirsty), skillicon idx=1
        rt.cpu->writeU8(symBar + 1u * 12u, 1u);
        rt.cpu->writeU16(symBar + 1u * 12u + 4u, 15u);
        rt.cpu->writeU16(symBar + 1u * 12u + 6u, 1u);
        // Slot 2: item id=6 (Healing Potion M), item icon=101, count=12
        rt.cpu->writeU8(symBar + 2u * 12u, 2u);
        rt.cpu->writeU16(symBar + 2u * 12u + 4u, 6u);
        rt.cpu->writeU16(symBar + 2u * 12u + 6u, 101u);
        rt.cpu->writeU32(symBar + 2u * 12u + 8u, 12u);
        // Slot 5: item id=9 (Mana Potion S), item icon=104, count=0 (depleted)
        rt.cpu->writeU8(symBar + 5u * 12u, 2u);
        rt.cpu->writeU16(symBar + 5u * 12u + 4u, 9u);
        rt.cpu->writeU16(symBar + 5u * 12u + 6u, 104u);
        rt.cpu->writeU32(symBar + 5u * 12u + 8u, 0u);
    }

    GameDatabase db;
    db.load(resDir);
    PartySystem party;
    party.init(resDir, db);
    party.syncFromRuntime(rt, db);

    // Simulate active cooldown on Slot 0 & low-MP on Slot 1 for visual verification
    LivePartyState previewParty = party.state();
    if (previewParty.members[0].present && previewParty.members[0].level <= 0) {
        previewParty.members[0].level = 5;
        previewParty.members[0].exp = 320;
        previewParty.members[0].nextExp = 500;
        previewParty.members[0].expPercent = 64;
    }
    previewParty.slots[0].cooldownRatio = 0.62f;
    previewParty.slots[0].cooldownRemainingSec = 4.2f;
    previewParty.slots[1].lowMp = true;
    previewParty.learnedSkills[0] = {true, 14, 0, 2, "Raging Charge"};
    previewParty.learnedSkills[1] = {true, 15, 1, 1, "Blood-thirsty"};
    previewParty.learnedSkills[2] = {true, 16, 2, 1, "Shield Bash"};
    previewParty.learnedSkills[3] = {true, 17, 3, 1, "Provoke"};
    const std::array<bool, 4> previewSlotsExist{true, true, false, false};

    SDL_Surface* topSurf = SDL_CreateRGBSurfaceWithFormat(0, 480, 320, 32, SDL_PIXELFORMAT_XRGB8888);
    SDL_Surface* botSurf = SDL_CreateRGBSurfaceWithFormat(0, 1024, 768, 32, SDL_PIXELFORMAT_XRGB8888);
    SDL_Renderer* topRen = SDL_CreateSoftwareRenderer(topSurf);
    SDL_Renderer* botRen = SDL_CreateSoftwareRenderer(botSurf);

    TileRenderer tileRenderer;
    UiAssets uiAssets;
    uiAssets.init(resDir, botRen);

    HudBottom hudBottom;
    ButtonSkillBindings bindings{}; // X=0, Y=1, R2=5

    GameUiSnapshot uiSnap = rt.readGameUiSnapshot();
    hudBottom.render(botRen, tileRenderer, party.currentMap(), previewParty,
                     uiSnap, bindings, BottomScreenMode::CommandDeck, 1,
                     true, "", &uiAssets, 0, previewSlotsExist, false, false);
    writeSurfacePpm(outDir + "/ui_verify_bottom_deck.ppm", botSurf);

    blitRgbaToXrgb(rt.gles->framebuffer.data(), 480, 320, topSurf);
    writeSurfacePpm(outDir + "/ui_verify_top_game.ppm", topSurf);

    // Lightweight Cutscene Control Deck preview (zero mirroring, 4-slot Quick Save + Del)
    hudBottom.render(botRen, tileRenderer, party.currentMap(), previewParty,
                     uiSnap, bindings, BottomScreenMode::CutsceneDeck, 2,
                     true, "Speed: 2x", &uiAssets, 1, previewSlotsExist, false, false);
    writeSurfacePpm(outDir + "/ui_verify_cutscene_deck.ppm", botSurf);

    // Dedicated Pause/Menu Deck preview (zero mirroring, 6 tabs + Learned Skills + Skill Bar + Pause Dock + Del)
    GameUiSnapshot pauseSnap = uiSnap;
    pauseSnap.inGameplayField = false;
    pauseSnap.gameState = 5;
    hudBottom.render(botRen, tileRenderer, party.currentMap(), previewParty,
                     pauseSnap, bindings, BottomScreenMode::MenuDeck, 1,
                     true, "Saved Slot 2", &uiAssets, 1, previewSlotsExist, true, true);
    writeSurfacePpm(outDir + "/ui_verify_pause_menu.ppm", botSurf);

    // Console Deck preview (Title / Class Select / Confirm Popup)
    GameUiSnapshot consoleSnap = uiSnap;
    consoleSnap.state = 6;
    consoleSnap.inGameplayField = false;
    consoleSnap.popupActive = true;
    hudBottom.render(botRen, tileRenderer, party.currentMap(), previewParty,
                     consoleSnap, bindings, BottomScreenMode::MenuDeck, 1,
                     true, "", &uiAssets, 1, previewSlotsExist, false, false);
    writeSurfacePpm(outDir + "/ui_verify_console_deck.ppm", botSurf);

    hudBottom.shutdown();
    uiAssets.shutdown();
    tileRenderer.shutdown();
    SDL_DestroyRenderer(botRen);
    SDL_DestroyRenderer(topRen);
    SDL_FreeSurface(botSurf);
    SDL_FreeSurface(topSurf);
    SDL_Quit();
    std::cout << "UI PREVIEW DUMPED OK!\n";
    return 0;
}
