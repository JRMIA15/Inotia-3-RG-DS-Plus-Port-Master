#include "game_database.hpp"
#include "hle_runtime.hpp"
#include "party_system.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

int countNonBlackPixels(const std::vector<uint8_t>& rgba) {
    int count = 0;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        if (rgba[i] > 8 || rgba[i + 1] > 8 || rgba[i + 2] > 8) count++;
    }
    return count;
}

bool writePpm(const std::string& path, int w, int h, const std::vector<uint8_t>& rgba) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs << "P6\n" << w << " " << h << "\n255\n";
    for (int i = 0; i < w * h; ++i) {
        ofs.write(reinterpret_cast<const char*>(&rgba[static_cast<size_t>(i) * 4u]), 3);
    }
    return static_cast<bool>(ofs);
}

} // namespace

int main(int argc, char** argv) {
    using namespace inotia3;

    if (argc < 4) {
        std::cerr << "Usage: inotia3_hle_test <hle_dir> <game_res_dir> <out_dir>\n";
        return 2;
    }
    std::string hleDir = argv[1];
    std::string resDir = argv[2];
    std::string outDir = argv[3];
    std::filesystem::create_directories(outDir);

    std::vector<std::string> logs;
    Inotia3HleRuntime rt;
    HleRuntimeConfig cfg;
    cfg.hleDir = hleDir;
    cfg.saveDir = outDir + "/saves";
    cfg.width = 480;
    cfg.height = 320;
    cfg.hookOptions.nativeLayoutPreset = NativeLayoutPreset::RgdsClean;
    cfg.hookOptions.nativeHudVisibility = NativeHudVisibility::HideAll;
    cfg.hookOptions.targetLogicFps = 0; // Native ~66ms timer
    cfg.onLog = [&](const std::string& msg) { logs.push_back(msg); };

    std::string err;
    if (!rt.init(cfg, &err)) {
        std::cerr << "HLE init failed: " << err << "\n";
        return 1;
    }

    std::cout << "ELF relocs=" << rt.elf.relocCount
              << " unresolved=" << rt.elf.unresolvedSymbols.size() << "\n";
    if (rt.elf.relocCount <= 100 || !rt.elf.unresolvedSymbols.empty()) {
        std::cerr << "ELF reloc/symbol check failed!\n";
        for (const auto& s : rt.elf.unresolvedSymbols) std::cerr << "  unresolved: " << s << "\n";
        return 1;
    }

    rt.boot(480, 320);

    auto tap = [&](int x, int y, int frames) {
        rt.queueTouchEvent("down", x, y);
        rt.tickFrame(50.0);
        rt.queueTouchEvent("up", x, y);
        for (int i = 0; i < frames; ++i) rt.tickFrame(50.0);
    };

    // Advance splash -> Title -> Main Menu (Hub auto-skipped)
    for (int i = 0; i < 150; ++i) rt.tickFrame(50.0);
    tap(240, 200, 140);
    tap(240, 260, 100);

    GameUiSnapshot menuSnap = rt.readGameUiSnapshot();
    int nonBlackMenu = countNonBlackPixels(rt.gles->framebuffer);
    std::cout << "MainMenu state=" << menuSnap.state
              << " gs=" << menuSnap.gameState
              << " ui=" << menuSnap.uiViewState
              << " sub=0x" << std::hex << menuSnap.cursorSubState << std::dec
              << " pop=" << menuSnap.popupActive
              << " widgets=" << menuSnap.widgets.size()
              << " nonBlack=" << nonBlackMenu
              << " drawCalls=" << rt.gles->drawCalls << "\n";
    if (menuSnap.state == 3 || menuSnap.widgets.empty() || nonBlackMenu < 500) {
        std::cerr << "MainMenu verification failed!\n";
        return 1;
    }
    writePpm(outDir + "/out_main_menu.ppm", 480, 320, rt.gles->framebuffer);

    // Navigate New Game -> Slot 1 -> Knight -> Intro -> Carnia Field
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

    GameUiSnapshot fieldSnap = rt.readGameUiSnapshot();
    int nonBlackField = countNonBlackPixels(rt.gles->framebuffer);
    std::cout << "Field state=" << fieldSnap.state
              << " gs=" << fieldSnap.gameState
              << " mapId=" << fieldSnap.mapId
              << " inField=" << fieldSnap.inGameplayField
              << " popup=" << fieldSnap.popupActive
              << " ifree=" << fieldSnap.isIfreeEvent
              << " skillEq=" << fieldSnap.inSkillEquip
              << " nonBlack=" << nonBlackField << "\n";
    if (!fieldSnap.inGameplayField || fieldSnap.mapId != 10 || nonBlackField < 500) {
        std::cerr << "Carnia Field entry failed!\n";
        return 1;
    }
    writePpm(outDir + "/out_carnia_field.ppm", 480, 320, rt.gles->framebuffer);

    // Verify RgdsClean hides VP slots
    if (!rt.hooks->shouldSuppressVpSlot(12) || !rt.hooks->shouldSuppressVpSlot(13) || !rt.hooks->shouldSuppressVpSlot(1)) {
        std::cerr << "RgdsClean VP suppression check failed!\n";
        return 1;
    }

    // Verify GameDatabase + Live Party Bridge
    GameDatabase db;
    if (!db.load(resDir)) {
        std::cerr << "GameDatabase load failed!\n";
        return 1;
    }
    PartySystem party;
    party.init(resDir, db);
    party.syncFromRuntime(rt, db);
    std::cout << "LiveParty size=" << party.state().partySize
              << " hero=" << party.state().members[0].name
              << " portraitIdx=" << party.state().members[0].portraitIdx
              << " hp=" << party.state().members[0].hp
              << " mp=" << party.state().members[0].mp
              << " map=" << party.state().mapName
              << " slot0=" << party.state().slots[0].label
              << " slot0Kind=" << static_cast<int>(party.state().slots[0].kind)
              << " slot0Icon=" << party.state().slots[0].iconAtlasIdx << "\n";
    uint32_t timerAddr = rt.hooks->sym("APPINFO_nTimer");
    uint16_t nativeTimerMs = timerAddr ? rt.cpu->readU16(timerAddr) : 0u;
    std::cout << "Native APPINFO_nTimer=" << nativeTimerMs << " ms\n";

    if (uint32_t symBar = rt.hooks->sym("PLAYER_ShortcutBar")) {
        // Check true kind==1 (SKILL) and kind==2 (ITEM) shortcut syncing
        uint8_t savedBytes[24];
        rt.cpu->readBytes(symBar + 12u, savedBytes, sizeof(savedBytes));
        // Slot 1 -> kind=1 (Skill), id=14 (Raging Charge), icon=0
        rt.cpu->writeU8(symBar + 12u, 1u);
        rt.cpu->writeU16(symBar + 12u + 4u, 14u);
        rt.cpu->writeU16(symBar + 12u + 6u, 0u);
        // Slot 2 -> kind=2 (Item), id=6 (Healing Potion (M)), icon=101
        rt.cpu->writeU8(symBar + 24u, 2u);
        rt.cpu->writeU16(symBar + 24u + 4u, 6u);
        rt.cpu->writeU16(symBar + 24u + 6u, 101u);
        party.syncFromRuntime(rt, db);
        if (party.state().slots[1].kind != 1u || party.state().slots[1].label != "Raging Charge" ||
            party.state().slots[1].iconAtlasIdx != 0) {
            std::cerr << "Skill shortcut kind==1 sync failed! label=" << party.state().slots[1].label
                      << " icon=" << party.state().slots[1].iconAtlasIdx << "\n";
            return 1;
        }
        if (party.state().slots[2].kind != 2u || party.state().slots[2].label != "Healing Potion (M)" ||
            party.state().slots[2].iconAtlasIdx != 101) {
            std::cerr << "Item shortcut kind==2 sync failed! label=" << party.state().slots[2].label
                      << " icon=" << party.state().slots[2].iconAtlasIdx << "\n";
            return 1;
        }
        rt.cpu->writeBytes(symBar + 12u, savedBytes, sizeof(savedBytes));
        party.syncFromRuntime(rt, db);
    }
    if (party.state().partySize < 1 || party.state().members[0].hp <= 0 ||
        party.state().members[0].maxHp < 30 || party.state().members[0].maxHp >= 10000 ||
        party.state().members[0].hp > party.state().members[0].maxHp || !party.hasLoadedMap()) {
        std::cerr << "LiveParty bridge check failed! hp=" << party.state().members[0].hp
                  << "/" << party.state().members[0].maxHp
                  << " mp=" << party.state().members[0].mp
                  << "/" << party.state().members[0].maxMp << "\n";
        return 1;
    }
    std::cout << "Live Hero stats: " << party.state().members[0].name
              << " HP " << party.state().members[0].hp << "/" << party.state().members[0].maxHp
              << " MP " << party.state().members[0].mp << "/" << party.state().members[0].maxMp << "\n";
    if (db.skillAtlasIndexForAct(14) != 0) {
        std::cerr << "skillAtlasIndexForAct(14) mismatch: " << db.skillAtlasIndexForAct(14) << "\n";
        return 1;
    }
    if (db.itemIconId(6) != 101) {
        std::cerr << "itemIconId(6) mismatch: " << db.itemIconId(6) << "\n";
        return 1;
    }
    if (party.state().members[0].portraitIdx != 0) {
        std::cerr << "portraitIdx mismatch for Hero: " << party.state().members[0].portraitIdx << "\n";
        return 1;
    }

    // Verify Diablo step movement in C++
    int startX = party.state().members[0].worldX;
    int startY = party.state().members[0].worldY;
    if (!rt.hooks->diabloMovement.stepInDirection(1, 0)) {
        std::cerr << "stepInDirection(1,0) returned false!\n";
        return 1;
    }
    for (int i = 0; i < 8; ++i) rt.tickFrame(50.0);
    party.syncFromRuntime(rt, db);
    std::cout << "After walk: (" << startX << "," << startY << ") -> ("
              << party.state().members[0].worldX << "," << party.state().members[0].worldY << ")\n";
    if (party.state().members[0].worldX == startX && party.state().members[0].worldY == startY) {
        std::cerr << "Hero did not move on stepInDirection!\n";
        return 1;
    }

    // Verify direct VP_TouchObject_Skill & Page toggle
    int pageAfter = rt.toggleShortcutPage();
    if (pageAfter != 6 || rt.toggleShortcutPage() != 0) {
        std::cerr << "Shortcut page toggle failed!\n";
        return 1;
    }
    uint32_t pAct = rt.cpu->readU32(rt.hooks->sym("PLAYER_pActivePlayer"));
    int potionSlot = -1;
    for (int i = 0; i < 6; ++i) {
        if (party.state().slots[static_cast<size_t>(i)].occupied &&
            party.state().slots[static_cast<size_t>(i)].kind == 2u) {
            potionSlot = i;
            break;
        }
    }
    if (potionSlot >= 0) {
        rt.cpu->writeU32(pAct + 0x17cu, 40u);
        if (!rt.hooks->triggerShortcutSlot(potionSlot)) {
            std::cerr << "triggerShortcutSlot failed!\n";
            return 1;
        }
        for (int i = 0; i < 8; ++i) rt.tickFrame(50.0);
        int32_t hpAfterPotion = rt.cpu->readS32(pAct + 0x17cu);
        if (hpAfterPotion <= 40) {
            std::cerr << "Shortcut Slot " << potionSlot << " potion did not heal HP! hpAfter=" << hpAfterPotion << "\n";
            return 1;
        }
        party.syncFromRuntime(rt, db);
        if (party.state().slots[static_cast<size_t>(potionSlot)].cooldownRatio <= 0.0f) {
            std::cerr << "Expected non-zero cooldownRatio after potion use!\n";
            return 1;
        }
    } else {
        // Initial spawn has Skill #0 (Raging Charge) equipped; cast it and verify cooldownRatio + MP spend
        int32_t mpBefore = rt.cpu->readS32(pAct + 0x180u);
        if (!rt.hooks->triggerShortcutSlot(0)) {
            std::cerr << "triggerShortcutSlot(0) failed!\n";
            return 1;
        }
        for (int i = 0; i < 6; ++i) rt.tickFrame(50.0);
        int32_t mpAfter = rt.cpu->readS32(pAct + 0x180u);
        party.syncFromRuntime(rt, db);
        std::cout << "Skill slot 0 cast: MP " << mpBefore << " -> " << mpAfter
                  << ", cooldownRatio=" << party.state().slots[0].cooldownRatio
                  << " (" << party.state().slots[0].cooldownRemainingSec << "s)\n";
        if (party.state().slots[0].cooldownRatio <= 0.0f && mpAfter >= mpBefore) {
            std::cerr << "Skill slot 0 trigger had no effect (cooldownRatio="
                      << party.state().slots[0].cooldownRatio << ", mp=" << mpAfter << ")\n";
            return 1;
        }
    }

    // Verify slow-mo (0.15x = 7.5 ms/frame) + direct world move + full Save/Load state round-trip
    for (int i = 0; i < 4; ++i) rt.tickFrame(7.5);
    auto worldMoveRes = rt.hooks->diabloMovement.issueWorldMove(party.state().members[0].worldX + 24,
                                                                 party.state().members[0].worldY);
    if (!worldMoveRes.accepted) {
        std::cerr << "issueWorldMove failed!\n";
        return 1;
    }
    rt.hooks->diabloMovement.cancel();

    std::string statePath = outDir + "/saves/test_state.sav";
    const size_t savedTexCount = rt.gles->textures.size();
    const uint32_t probeBefore = rt.libc->mallocGuest(64);
    rt.libc->freeGuest(probeBefore);

    auto tSave0 = std::chrono::steady_clock::now();
    if (!rt.saveStateToFile(statePath)) {
        std::cerr << "saveStateToFile failed!\n";
        return 1;
    }
    auto tSave1 = std::chrono::steady_clock::now();
    auto saveMs = std::chrono::duration_cast<std::chrono::milliseconds>(tSave1 - tSave0).count();
    auto saveBytes = std::filesystem::file_size(statePath);
    std::cout << "I3SS v3 saveStateToFile: " << saveBytes << " bytes in " << saveMs << " ms\n";
    if (saveBytes > 8u * 1024u * 1024u) {
        std::cerr << "Compressed save state too large! bytes=" << saveBytes << "\n";
        return 1;
    }
    uint64_t savedCycles = rt.cpu->cycles;
    uint32_t leakedAlloc = rt.libc->mallocGuest(4096);
    rt.gles->textures[999999u] = GlesTexture{999999u, 2, 2, {1, 2, 3, 4}, 0x2600u, 0x2600u, 0x2901u, 0x2901u, true};
    rt.tickFrame(50.0);

    if (!rt.loadStateFromFile(statePath) || rt.cpu->cycles != savedCycles) {
        std::cerr << "loadStateFromFile round-trip mismatch!\n";
        return 1;
    }
    if (rt.gles->textures.size() != savedTexCount || rt.gles->textures.count(999999u) != 0) {
        std::cerr << "GLES1 texture state was not restored on loadStateFromFile!\n";
        return 1;
    }
    const uint32_t probeAfter = rt.libc->mallocGuest(64);
    if (probeAfter != probeBefore || probeAfter == leakedAlloc) {
        // Heap restored deterministically if the first post-save 64-byte block matches
        if (probeAfter != probeBefore) {
            std::cerr << "Guest heap state mismatch after loadStateFromFile! before=" << probeBefore << " after=" << probeAfter << "\n";
            return 1;
        }
    }
    rt.libc->freeGuest(probeAfter);

    int wDialog = rt.jni->measureLineWidth("Hello World! This is a long Carnia dialog.", 14);
    std::cout << "measureLineWidth(42 chars, size=14)=" << wDialog << "\n";
    if (wDialog >= 280) {
        std::cerr << "Proportional dialog text still too wide! w=" << wDialog << "\n";
        return 1;
    }

    // Regression A: Native .sav files MUST persist across LibcHle restarts, while state0..3.sav are excluded
    {
        std::string persistDir = outDir + "/saves_persist";
        std::filesystem::remove_all(persistDir);
        std::filesystem::create_directories(persistDir);
        {
            std::ofstream ofs1(persistDir + "/inotia3_0.sav", std::ios::binary);
            ofs1 << "NATIVESAVE";
            std::ofstream ofs2(persistDir + "/save0.dat", std::ios::binary);
            ofs2 << "DATSAVE";
            std::ofstream ofs3(persistDir + "/state0.sav", std::ios::binary);
            ofs3 << "QUICKSTATE";
        }
        ArmCpu cpuP(2 * 1024 * 1024);
        LibcOptions lop;
        lop.saveDir = persistDir;
        LibcHle libcP(cpuP, lop);
        if (libcP.vfiles.count(libcP.normalizePath("inotia3_0.sav")) == 0 ||
            libcP.vfiles.count(libcP.normalizePath("save0.dat")) == 0 ||
            libcP.vfiles.count(libcP.normalizePath("state0.sav")) != 0) {
            std::cerr << "Native save persistence regression failed!\n";
            return 1;
        }
        std::filesystem::remove_all(persistDir);
    }

    // Regression B: GetStringWidth matches DrawText padded width (fixes 'Luci' -> 'Lucio' clipping)
    {
        auto findDrawMeth = [&](const char* mname) -> uint32_t {
            uint32_t clsRef = 0;
            uint32_t fc = rt.cpu->readU32(rt.jni->envPtr);
            (void)fc;
            uint32_t strPtr = rt.libc->allocString("Lucio");
            uint32_t jstr = 0;
            // Use GetMethodID + NewStringUTF via JNI vtable on rt.cpu
            uint32_t jniTbl = rt.cpu->readU32(rt.jni->envPtr);
            uint32_t newUtfTrap = rt.cpu->readU32(jniTbl + 167u * 4u);
            uint32_t getMidTrap = rt.cpu->readU32(jniTbl + 33u * 4u);
            uint32_t callIntTrap = rt.cpu->readU32(jniTbl + 48u * 4u); // CallIntMethod (group=4, style=0 -> 34+4*3=46? Wait!)
            (void)mname; (void)clsRef; (void)strPtr; (void)jstr; (void)newUtfTrap; (void)getMidTrap; (void)callIntTrap;
            return 0;
        };
        (void)findDrawMeth;
        int wLucio = rt.jni->measureLineWidth("Lucio", 14);
        uint32_t jniTbl = rt.cpu->readU32(rt.jni->envPtr);
        uint32_t fnGetMid = rt.cpu->readU32(jniTbl + 33u * 4u);
        uint32_t fnNewStr = rt.cpu->readU32(jniTbl + 167u * 4u);
        uint32_t fnNewBytes = rt.cpu->readU32(jniTbl + 176u * 4u);
        uint32_t fnGetBytes = rt.cpu->readU32(jniTbl + 184u * 4u);
        uint32_t fnCallInt = rt.cpu->readU32(jniTbl + (34u + 5u * 3u) * 4u); // group 5 = CallIntMethod
        uint32_t strLuci = rt.libc->allocString("Lucio");
        uint32_t jStr = static_cast<uint32_t>(rt.cpu->callFunction(fnNewStr, {rt.jni->envPtr, strLuci}));
        uint32_t mName = rt.libc->allocString("GetStringWidth");
        uint32_t mSig = rt.libc->allocString("(Ljava/lang/String;I)I");
        uint32_t midWidth = static_cast<uint32_t>(rt.cpu->callFunction(fnGetMid, {rt.jni->envPtr, rt.jni->rendererClassRef, mName, mSig}));
        int gw = rt.cpu->callFunction(fnCallInt, {rt.jni->envPtr, rt.jni->activityRef, midWidth, jStr, 14u});
        uint32_t jBytes = static_cast<uint32_t>(rt.cpu->callFunction(fnNewBytes, {rt.jni->envPtr, 6u}));
        uint32_t bPtr = static_cast<uint32_t>(rt.cpu->callFunction(fnGetBytes, {rt.jni->envPtr, jBytes, 0u}));
        rt.cpu->writeBytes(bPtr, reinterpret_cast<const uint8_t*>("Lucio"), 6);
        uint32_t mDraw = rt.libc->allocString("DrawText");
        uint32_t mDrawSig = rt.libc->allocString("([BIII)I");
        uint32_t midDraw = static_cast<uint32_t>(rt.cpu->callFunction(fnGetMid, {rt.jni->envPtr, rt.jni->rendererClassRef, mDraw, mDrawSig}));
        int dw = rt.cpu->callFunction(fnCallInt, {rt.jni->envPtr, rt.jni->activityRef, midDraw, jBytes, 14u, 0u, 0u});
        if (gw < wLucio + 2 || dw != gw) {
            std::cerr << "GetStringWidth padding mismatch! gw=" << gw << " dw=" << dw << " raw=" << wLucio << "\n";
            return 1;
        }
    }

    // Regression C: GLES1 Multiply Blend (GL_DST_COLOR, GL_ZERO) leaves background intact for pure white texels
    {
        ArmCpu gCpu(1024 * 1024);
        Gles1Hle gl(gCpu, 16, 16);
        std::fill(gl.framebuffer.begin(), gl.framebuffer.end(), 0u);
        for (size_t i = 0; i < gl.framebuffer.size(); i += 4) {
            gl.framebuffer[i] = 210u; gl.framebuffer[i + 1] = 185u; gl.framebuffer[i + 2] = 140u; gl.framebuffer[i + 3] = 255u;
        }
        auto fn = [&](const char* nm, std::vector<uint32_t> args) {
            auto f = gl.resolveFunction(nm);
            for (size_t i = 0; i < args.size() && i < 4; ++i) gCpu.r[i] = args[i];
            if (args.size() > 4) {
                gCpu.r[13] = 0x80000u;
                for (size_t i = 4; i < args.size(); ++i) gCpu.writeU32(0x80000u + static_cast<uint32_t>((i - 4) * 4), args[i]);
            }
            (*f)(gCpu);
        };
        uint32_t texArr = 0x10000u, whitePx = 0x11000u, verts = 0x12000u, uvs = 0x13000u;
        std::vector<uint8_t> whiteData(4 * 4 * 4, 255u);
        gCpu.writeBytes(whitePx, whiteData.data(), whiteData.size());
        fn("glGenTextures", {1u, texArr});
        uint32_t tid = gCpu.readU32(texArr);
        fn("glBindTexture", {0x0de1u, tid});
        fn("glTexImage2D", {0x0de1u, 0u, 0x1908u, 4u, 4u, 0u, 0x1908u, 0x1401u, whitePx});
        float vq[8] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
        float uvq[8] = {0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f};
        for (int i = 0; i < 8; ++i) {
            uint32_t vb = 0, ub = 0;
            std::memcpy(&vb, &vq[i], 4);
            std::memcpy(&ub, &uvq[i], 4);
            gCpu.writeU32(verts + static_cast<uint32_t>(i * 4), vb);
            gCpu.writeU32(uvs + static_cast<uint32_t>(i * 4), ub);
        }
        fn("glEnable", {0x0de1u});
        fn("glEnable", {0x0be2u});
        fn("glBlendFunc", {0x0306u, 0u}); // GL_DST_COLOR, GL_ZERO
        fn("glEnableClientState", {0x8074u});
        fn("glEnableClientState", {0x8078u});
        fn("glVertexPointer", {2u, 0x1406u, 0u, verts});
        fn("glTexCoordPointer", {2u, 0x1406u, 0u, uvs});
        fn("glDrawArrays", {0x0005u, 0u, 4u});
        if (gl.framebuffer[0] != 210u || gl.framebuffer[1] != 185u || gl.framebuffer[2] != 140u) {
            std::cerr << "GLES1 multiply blend white-box regression failed! rgb=("
                      << int(gl.framebuffer[0]) << "," << int(gl.framebuffer[1]) << "," << int(gl.framebuffer[2]) << ")\n";
            return 1;
        }
    }

    // Regression D: I3SS v4 cross-session JNI methodID + DrawText integrity (fixes 'Magic' names on load)
    {
        std::string crossPath = outDir + "/saves/cross_session_v4.sav";
        uint32_t jniTbl = rt.cpu->readU32(rt.jni->envPtr);
        uint32_t fnGetMid = rt.cpu->readU32(jniTbl + 33u * 4u);
        uint32_t fnNewBytes = rt.cpu->readU32(jniTbl + 176u * 4u);
        uint32_t fnGetBytes = rt.cpu->readU32(jniTbl + 184u * 4u);
        uint32_t fnCallInt = rt.cpu->readU32(jniTbl + (34u + 5u * 3u) * 4u);
        uint32_t jBytes = static_cast<uint32_t>(rt.cpu->callFunction(fnNewBytes, {rt.jni->envPtr, 16u}));
        uint32_t bPtr = static_cast<uint32_t>(rt.cpu->callFunction(fnGetBytes, {rt.jni->envPtr, jBytes, 0u}));
        rt.cpu->writeBytes(bPtr, reinterpret_cast<const uint8_t*>("Magic"), 6);
        uint32_t mDraw = rt.libc->allocString("DrawText");
        uint32_t mSig = rt.libc->allocString("([BIII)I");
        uint32_t cachedMid = static_cast<uint32_t>(rt.cpu->callFunction(fnGetMid, {rt.jni->envPtr, rt.jni->rendererClassRef, mDraw, mSig}));
        rt.cpu->callFunction(fnCallInt, {rt.jni->envPtr, rt.jni->activityRef, cachedMid, jBytes, 14u, 0u, 0u});
        if (!rt.saveStateToFile(crossPath)) {
            std::cerr << "I3SS v4 cross-session save failed!\n";
            return 1;
        }

        Inotia3HleRuntime rt2;
        if (!rt2.init(cfg, &err)) {
            std::cerr << "rt2 init failed: " << err << "\n";
            return 1;
        }
        rt2.boot(480, 320);
        if (!rt2.loadStateFromFile(crossPath)) {
            std::cerr << "I3SS v4 cross-session load failed!\n";
            return 1;
        }
        uint32_t bPtr2 = static_cast<uint32_t>(rt2.cpu->callFunction(fnGetBytes, {rt2.jni->envPtr, jBytes, 0u}));
        rt2.cpu->writeBytes(bPtr2, reinterpret_cast<const uint8_t*>("Goblin!"), 8);
        int wGoblin = rt2.cpu->callFunction(fnCallInt, {rt2.jni->envPtr, rt2.jni->activityRef, cachedMid, jBytes, 14u, 0u, 0u});
        if (wGoblin <= 0) {
            std::cerr << "I3SS v4 DrawText with cached jmethodID failed after cross-session load! w=" << wGoblin << "\n";
            return 1;
        }
    }

    // Regression E: DrawTextInRect stride == rectW (prevents tattered/sheared text)
    {
        uint32_t jniTbl = rt.cpu->readU32(rt.jni->envPtr);
        uint32_t fnGetMid = rt.cpu->readU32(jniTbl + 33u * 4u);
        uint32_t fnNewBytes = rt.cpu->readU32(jniTbl + 176u * 4u);
        uint32_t fnGetBytes = rt.cpu->readU32(jniTbl + 184u * 4u);
        uint32_t fnCallInt = rt.cpu->readU32(jniTbl + (34u + 5u * 3u) * 4u);
        uint32_t fnCallVoid = rt.cpu->readU32(jniTbl + (34u + 10u * 3u) * 4u);
        uint32_t fnNewIntArr = rt.cpu->readU32(jniTbl + 179u * 4u);
        uint32_t fnGetIntElems = rt.cpu->readU32(jniTbl + 187u * 4u);

        const char* msg = "Welcome to Carnia Frontier, young adventurer!";
        uint32_t msgLen = static_cast<uint32_t>(std::strlen(msg));
        uint32_t jBytes = static_cast<uint32_t>(rt.cpu->callFunction(fnNewBytes, {rt.jni->envPtr, msgLen + 1u}));
        uint32_t bPtr = static_cast<uint32_t>(rt.cpu->callFunction(fnGetBytes, {rt.jni->envPtr, jBytes, 0u}));
        rt.cpu->writeBytes(bPtr, reinterpret_cast<const uint8_t*>(msg), msgLen + 1u);

        uint32_t jSizeArr = static_cast<uint32_t>(rt.cpu->callFunction(fnNewIntArr, {rt.jni->envPtr, 2u}));
        uint32_t mMeasure = rt.libc->allocString("GetStringWidthHeightInRect");
        uint32_t mMeasureSig = rt.libc->allocString("(Ljava/lang/String;IIII[I)I");
        uint32_t midMeasure = static_cast<uint32_t>(rt.cpu->callFunction(fnGetMid, {rt.jni->envPtr, rt.jni->rendererClassRef, mMeasure, mMeasureSig}));
        uint32_t jStr = rt.jni->allocString(msg);
        rt.cpu->callFunction(fnCallInt, {rt.jni->envPtr, rt.jni->activityRef, midMeasure, jStr, 14u, 0u, 120u, 1u, jSizeArr});
        uint32_t sizePtr = static_cast<uint32_t>(rt.cpu->callFunction(fnGetIntElems, {rt.jni->envPtr, jSizeArr, 0u}));
        int32_t measuredW = rt.cpu->readS32(sizePtr);
        int32_t measuredH = rt.cpu->readS32(sizePtr + 4u);
        if (measuredW <= 0 || measuredW > 120 || measuredH <= 14) {
            std::cerr << "GetStringWidthHeightInRect failed! w=" << measuredW << " h=" << measuredH << "\n";
            return 1;
        }

        uint32_t mDrawRect = rt.libc->allocString("DrawTextInRect");
        uint32_t mDrawRectSig = rt.libc->allocString("([BIIIII)V");
        uint32_t midDrawRect = static_cast<uint32_t>(rt.cpu->callFunction(fnGetMid, {rt.jni->envPtr, rt.jni->rendererClassRef, mDrawRect, mDrawRectSig}));
        rt.cpu->callFunction(fnCallVoid, {rt.jni->envPtr, rt.jni->activityRef, midDrawRect, jBytes, 14u, 0u, 0u, 120u, 1u});

        uint32_t mGetPx = rt.libc->allocString("GetPixelArray");
        uint32_t mGetPxSig = rt.libc->allocString("()[I");
        uint32_t midGetPx = static_cast<uint32_t>(rt.cpu->callFunction(fnGetMid, {rt.jni->envPtr, rt.jni->rendererClassRef, mGetPx, mGetPxSig}));
        uint32_t fnCallObj = rt.cpu->readU32(jniTbl + (34u + 0u * 3u) * 4u);
        uint32_t pxArrRef = static_cast<uint32_t>(rt.cpu->callFunction(fnCallObj, {rt.jni->envPtr, rt.jni->activityRef, midGetPx}));
        uint32_t pxPtr = static_cast<uint32_t>(rt.cpu->callFunction(fnGetIntElems, {rt.jni->envPtr, pxArrRef, 0u}));
        int nonZeroTop = 0;
        for (int row = 1; row <= 12; ++row) {
            for (int col = 0; col < 120; ++col) {
                if (rt.cpu->readU32(pxPtr + static_cast<uint32_t>((row * 120 + col) * 4)) != 0u) nonZeroTop++;
            }
        }
        if (nonZeroTop == 0) {
            std::cerr << "DrawTextInRect produced no pixels at stride 120!\n";
            return 1;
        }
    }

    // Regression F: Native soft-float & divmod accel verification
    {
        auto f2u = [](float f) -> uint32_t { uint32_t u = 0; std::memcpy(&u, &f, 4); return u; };
        auto u2f = [](uint32_t u) -> float { float f = 0; std::memcpy(&f, &u, 4); return f; };
        uint32_t symFadd = rt.hooks->sym("__aeabi_fadd");
        uint32_t symFmul = rt.hooks->sym("__aeabi_fmul");
        uint32_t symDivsf3 = rt.hooks->sym("__divsf3");
        uint32_t symI2f = rt.hooks->sym("__aeabi_i2f");
        uint32_t symF2iz = rt.hooks->sym("__aeabi_f2iz");
        if (symFadd && symFmul && symDivsf3 && symI2f && symF2iz) {
            uint32_t rAdd = static_cast<uint32_t>(rt.cpu->callFunction(symFadd, {f2u(1.5f), f2u(2.25f)}));
            uint32_t rMul = static_cast<uint32_t>(rt.cpu->callFunction(symFmul, {f2u(3.0f), f2u(4.5f)}));
            uint32_t rDiv = static_cast<uint32_t>(rt.cpu->callFunction(symDivsf3, {f2u(9.0f), f2u(2.0f)}));
            uint32_t rI2f = static_cast<uint32_t>(rt.cpu->callFunction(symI2f, {static_cast<uint32_t>(-7)}));
            int32_t rF2iz = rt.cpu->callFunction(symF2iz, {f2u(-7.8f)});
            if (std::abs(u2f(rAdd) - 3.75f) > 1e-5f || std::abs(u2f(rMul) - 13.5f) > 1e-5f ||
                std::abs(u2f(rDiv) - 4.5f) > 1e-5f || std::abs(u2f(rI2f) + 7.0f) > 1e-5f || rF2iz != -7) {
                std::cerr << "Soft-float accel regression failed!\n";
                return 1;
            }
        }
    }

    // Regression G: Direct skill binding via assignShortcutSkill
    {
        if (!rt.hooks->assignShortcutSkill(2, 14u)) {
            std::cerr << "assignShortcutSkill(2, 14) failed!\n";
            return 1;
        }
        party.syncFromRuntime(rt, db, true);
        if (!party.state().slots[2].occupied || party.state().slots[2].kind != 1u ||
            party.state().slots[2].itemOrActId != 14u) {
            std::cerr << "assignShortcutSkill did not populate Slot 2 with actId=14!\n";
            return 1;
        }
        if (!party.state().learnedSkills[0].learned ||
            party.state().learnedSkills[0].level < 1u ||
            party.state().learnedSkills[0].level > 20u) {
            std::cerr << "Skill level out of range! got Lv."
                      << static_cast<int>(party.state().learnedSkills[0].level) << "\n";
            return 1;
        }
        std::cout << "Prologue skill[0]=" << party.state().learnedSkills[0].name
                  << " Lv." << static_cast<int>(party.state().learnedSkills[0].level) << "\n";
    }

    // Regression H: UTIL_GetDirection(0,0,dx,dy) + stepInDirection(+1,0) moves X positively + held tick
    {
        uint32_t symUtilDir = rt.hooks->sym("UTIL_GetDirection");
        if (!symUtilDir) {
            std::cerr << "Missing UTIL_GetDirection!\n";
            return 1;
        }
        int32_t dRight = rt.cpu->callFunction(symUtilDir, {0u, 0u, 1u, 0u});
        int32_t dLeft = rt.cpu->callFunction(symUtilDir, {0u, 0u, static_cast<uint32_t>(-1), 0u});
        int32_t dUp = rt.cpu->callFunction(symUtilDir, {0u, 0u, 0u, static_cast<uint32_t>(-1)});
        int32_t dDown = rt.cpu->callFunction(symUtilDir, {0u, 0u, 0u, 1u});
        if (dRight == dLeft || dUp == dDown) {
            std::cerr << "UTIL_GetDirection 4-arg failed! R=" << dRight << " L=" << dLeft << " U=" << dUp << " D=" << dDown << "\n";
            return 1;
        }
        uint32_t pAct = rt.cpu->readU32(rt.hooks->sym("PLAYER_pActivePlayer"));
        int16_t x0 = rt.cpu->readS16(pAct + 2u);
        if (!rt.hooks->diabloMovement.stepInDirection(1, 0)) {
            std::cerr << "stepInDirection(1, 0) failed!\n";
            return 1;
        }
        int16_t x1 = rt.cpu->readS16(pAct + 2u);
        if (x1 <= x0) {
            std::cerr << "stepInDirection(+1, 0) did not move X positively! x0=" << x0 << " x1=" << x1 << "\n";
            return 1;
        }
        rt.hooks->diabloMovement.setHeldDirection(-1, 0);
        uint32_t symGetAnimFrame = rt.hooks->sym("CHAR_GetAnimationFrame");
        uint32_t symDrawEx = rt.hooks->sym("CHAR_DrawEx");
        uint32_t symFindAction = rt.hooks->sym("CHAR_FindAction");
        uint32_t pWalkObj = symFindAction ? rt.cpu->callFunction(symFindAction, {pAct, 1u}) : 0u;
        int32_t expectedWalkAnimId = pWalkObj ? rt.cpu->readS16(pWalkObj + 4u) : 10;
        struct DrawCap {
            bool active = true;
            uint32_t pAct = 0;
            uint32_t symDrawEx = 0;
            int32_t expectedAnimId = 10;
            int hits = 0;
            std::vector<int32_t> frames;
        };
        auto drawCap = std::make_shared<DrawCap>();
        drawCap->pAct = pAct;
        drawCap->symDrawEx = symDrawEx;
        drawCap->expectedAnimId = expectedWalkAnimId;
        if (symDrawEx) {
            rt.cpu->registerTrap(symDrawEx, "TEST:CHAR_DrawEx", [drawCap](ArmCpu& c) {
                if (drawCap->active && c.r[0] == drawCap->pAct) {
                    int32_t animId = c.readS32(c.r[13] + 0u);
                    int32_t frame = c.readS32(c.r[13] + 4u);
                    if (animId == drawCap->expectedAnimId) {
                        drawCap->hits++;
                        drawCap->frames.push_back(frame);
                    }
                }
                c.callOriginal(drawCap->symDrawEx, {c.r[0], c.r[1], c.r[2], c.r[3]});
            });
        }
        std::vector<int32_t> walkFrames;
        for (int t = 0; t < 4; ++t) {
            rt.tickFrame(66.0);
            if (symGetAnimFrame) {
                walkFrames.push_back(rt.cpu->callFunction(symGetAnimFrame, {pAct}));
            }
        }
        drawCap->active = false;
        const int walkAnimDrawHits = drawCap->hits;
        const std::vector<int32_t>& renderedWalkFrames = drawCap->frames;
        int16_t x2 = rt.cpu->readS16(pAct + 2u);
        uint32_t pWalkAct = rt.cpu->readU32(pAct + 0x1ccu);
        uint16_t walkActId = pWalkAct ? rt.cpu->readU16(pWalkAct) : 0u;
        rt.hooks->diabloMovement.clearHeldDirection();
        uint32_t pIdleAct = rt.cpu->readU32(pAct + 0x1ccu);
        uint16_t idleActId = pIdleAct ? rt.cpu->readU16(pIdleAct) : 99u;
        if (x2 >= x1) {
            std::cerr << "setHeldDirection(-1, 0) did not move X negatively! x1=" << x1 << " x2=" << x2 << "\n";
            return 1;
        }
        if (walkActId != 1u || idleActId != 0u) {
            std::cerr << "Walk/Idle animation mismatch! walkActId=" << walkActId << " idleActId=" << idleActId << "\n";
            return 1;
        }
        if (symGetAnimFrame) {
            bool sawDistinct = false;
            for (size_t i = 1; i < walkFrames.size(); ++i) {
                if (walkFrames[i] != walkFrames[0]) { sawDistinct = true; break; }
            }
            if (!sawDistinct) {
                std::cerr << "Walk animation frame stayed frozen at " << walkFrames[0] << "!\n";
                return 1;
            }
        }
        if (symDrawEx) {
            bool sawDistinctDraw = false;
            for (size_t i = 1; i < renderedWalkFrames.size(); ++i) {
                if (renderedWalkFrames[i] != renderedWalkFrames[0]) { sawDistinctDraw = true; break; }
            }
            if (walkAnimDrawHits < 2 || !sawDistinctDraw) {
                std::cerr << "CHAR_DrawEx did not render advancing walk animation! hits=" << walkAnimDrawHits << "\n";
                return 1;
            }
        }
        if (rt.cpu->readU8(pAct + 0x1d8u) != 0u || rt.cpu->readU8(pAct + 0x1d9u) != 0u) {
            std::cerr << "Idle animation frame did not reset to 0!\n";
            return 1;
        }
        if (rt.hooks->sym("GAMEPLAY_GoMapLinkByChar") == 0u || rt.hooks->sym("CHAR_Move") == 0u) {
            std::cerr << "Missing GAMEPLAY_GoMapLinkByChar or CHAR_Move!\n";
            return 1;
        }
        rt.hooks->diabloMovement.cancel();
    }

    // Regression I: Character Select "Do you want to go with this character?" confirm via triggerPopupConfirm()
    {
        Inotia3HleRuntime rt3;
        if (!rt3.init(cfg, &err)) {
            std::cerr << "rt3 init failed: " << err << "\n";
            return 1;
        }
        rt3.boot(480, 320);
        auto tap3 = [&](int x, int y, int frames) {
            rt3.queueTouchEvent("down", x, y);
            rt3.tickFrame(50.0);
            rt3.queueTouchEvent("up", x, y);
            for (int i = 0; i < frames; ++i) rt3.tickFrame(50.0);
        };
        for (int i = 0; i < 150; ++i) rt3.tickFrame(50.0);
        tap3(240, 200, 140);
        tap3(240, 260, 100);
        tap3(240, 142, 40);
        tap3(240, 89, 40);
        tap3(68, 270, 15);
        GameUiSnapshot popSnap = rt3.readGameUiSnapshot();
        std::cout << "ClassSelect confirm popupActive=" << popSnap.popupActive
                  << " state=" << popSnap.state << " gs=" << popSnap.gameState << "\n";
        if (!popSnap.popupActive) {
            std::cerr << "Expected popupActive=1 on ClassSelect confirm dialog!\n";
            return 1;
        }
        if (!rt3.hooks->triggerPopupConfirm()) {
            std::cerr << "triggerPopupConfirm() returned false on ClassSelect confirm dialog!\n";
            return 1;
        }
        for (int i = 0; i < 40; ++i) rt3.tickFrame(50.0);
        GameUiSnapshot afterSnap = rt3.readGameUiSnapshot();
        if (afterSnap.popupActive) {
            std::cerr << "ClassSelect confirm popup did not close after triggerPopupConfirm()!\n";
            return 1;
        }
    }

    // Regression J: Pause Menu TouchUIView widgets + menuCursorActive + exit via SafeBack
    {
        if (!rt.hooks->triggerMenu()) {
            std::cerr << "triggerMenu() failed!\n";
            return 1;
        }
        for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
        GameUiSnapshot pauseSnap = rt.readGameUiSnapshot();
        std::cout << "PauseMenu gs=" << pauseSnap.gameState
                  << " widgets=" << pauseSnap.widgets.size()
                  << " menuCursorActive=" << pauseSnap.menuCursorActive << "\n";
        if (pauseSnap.widgets.empty() || !pauseSnap.menuCursorActive) {
            std::cerr << "PauseMenu did not expose TouchUIView widgets or menuCursorActive!\n";
            return 1;
        }
        rt.triggerSafeBack();
        for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
    }

    // Regression K: Built-in SAVE_Save persists across full runtime restart (HubSave_MoveFile does not delete save0.dat)
    {
        uint32_t symSave = rt.hooks->sym("SAVE_Save");
        if (!symSave || rt.cpu->callFunction(symSave, {}) != 1) {
            std::cerr << "SAVE_Save() failed in Regression K!\n";
            return 1;
        }
        if (!std::filesystem::exists(cfg.saveDir + "/save0.dat") ||
            std::filesystem::exists(cfg.saveDir + "/i_pack.dat") ||
            std::filesystem::exists(cfg.saveDir + "/i_tile.dat")) {
            std::cerr << "Save dir persistence filter failed!\n";
            return 1;
        }

        Inotia3HleRuntime rtRestart;
        if (!rtRestart.init(cfg, &err)) {
            std::cerr << "rtRestart init failed: " << err << "\n";
            return 1;
        }
        rtRestart.boot(480, 320);
        for (int i = 0; i < 150; ++i) rtRestart.tickFrame(50.0);
        auto tapR = [&](int x, int y, int frames) {
            rtRestart.queueTouchEvent("down", x, y);
            rtRestart.tickFrame(50.0);
            rtRestart.queueTouchEvent("up", x, y);
            for (int i = 0; i < frames; ++i) rtRestart.tickFrame(50.0);
        };
        tapR(240, 200, 140);
        tapR(240, 260, 100);

        uint32_t symLoadData = rtRestart.hooks->sym("SAVE_LoadData");
        uint32_t bufPtrAddr = rtRestart.libc->mallocGuest(8);
        uint32_t szAddr = rtRestart.libc->mallocGuest(8);
        rtRestart.cpu->writeU32(bufPtrAddr, 0);
        rtRestart.cpu->writeU32(szAddr, 0);
        int32_t ldRc = symLoadData ? rtRestart.cpu->callFunction(symLoadData, {0u, bufPtrAddr, szAddr}) : 0;
        if (ldRc != 1 || !std::filesystem::exists(cfg.saveDir + "/save0.dat")) {
            std::cerr << "Built-in save lost after restart! ldRc=" << ldRc
                      << " exists=" << std::filesystem::exists(cfg.saveDir + "/save0.dat") << "\n";
            return 1;
        }
        std::cout << "Built-in Save/Restart verified: save0.dat (" << rtRestart.cpu->readU32(szAddr) << " B) survived restart!\n";
    }

    // Regression L: Pause -> System sub-tab exposes Save/Help/Settings/MainMenu and Settings sub-screen controls
    {
        if (!rt.hooks->triggerMenu()) {
            std::cerr << "Regression L: triggerMenu() failed!\n";
            return 1;
        }
        for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
        tap(418, 283, 12); // System tab
        GameUiSnapshot sysSnap = rt.readGameUiSnapshot();
        std::cout << "PauseSystem uiViewState=" << sysSnap.uiViewState
                  << " widgets=" << sysSnap.widgets.size() << "\n";
        if (sysSnap.uiViewState != 6 || sysSnap.widgets.size() < 12 ||
            sysSnap.widgets[0].centerX != 234 || sysSnap.widgets[0].centerY != 77) {
            std::cerr << "Regression L: System tab did not expose SAVE widget at (234,77)!\n";
            return 1;
        }
        // Tap Settings (widgets[2] at centerY=145)
        tap(sysSnap.widgets[2].centerX, sysSnap.widgets[2].centerY, 12);
        GameUiSnapshot setSnap = rt.readGameUiSnapshot();
        std::cout << "PauseSettings uiViewState=" << setSnap.uiViewState
                  << " widgets=" << setSnap.widgets.size() << "\n";
        if (setSnap.uiViewState != 8 || setSnap.widgets.size() != 6 ||
            setSnap.widgets.back().centerX != 395 || setSnap.widgets.back().centerY != 50) {
            std::cerr << "Regression L: Settings sub-screen widgets mismatch!\n";
            return 1;
        }
        // Close Settings -> back to System -> tap Save (widgets[0]) -> verify popupActive
        tap(395, 50, 12);
        tap(234, 77, 12);
        GameUiSnapshot savePop = rt.readGameUiSnapshot();
        if (!savePop.popupActive) {
            std::cerr << "Regression L: tapping System->Save did not open confirmation popup!\n";
            return 1;
        }
        // Cancel Save popup (right button) & exit Pause back to field
        if (savePop.widgets.size() >= 2) {
            tap(savePop.widgets[1].centerX, savePop.widgets[1].centerY, 10);
        } else {
            rt.triggerSafeBack();
            for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
        }
        rt.triggerSafeBack();
        for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
    }

    // Regression M: Session 2 restart (built-in Continue AND saveStateToFile/loadStateFromFile) plays non-zero audio with single active BGM
    {
        std::error_code ec;
        std::filesystem::remove(outDir + "/saves/reg_m_state0.sav", ec);
        const std::string statePath = outDir + "/reg_m_state0.sav";
        if (!rt.saveStateToFile(statePath)) {
            std::cerr << "Regression M: saveStateToFile failed!\n";
            return 1;
        }

        int s2PlayCount = 0;
        int s2ZeroVolCount = 0;
        int s2NonAmbienceBgmPlays = 0;
        Inotia3HleRuntime rtAudio;
        HleRuntimeConfig aCfg = cfg;
        aCfg.jniOptions.onSoundPlay = [&](int id, int) {
            s2PlayCount++;
            if (id >= 160) {
                // Only count non-ambience BGM during loadStateFromFile phase below
                s2NonAmbienceBgmPlays++;
            }
        };
        aCfg.jniOptions.onSoundSetVolume = [&](int, int v) {
            if (v <= 0) s2ZeroVolCount++;
        };
        aCfg.jniOptions.onSoundStreamVolume = [&](int v, bool) {
            if (v <= 0) s2ZeroVolCount++;
        };
        aCfg.jniOptions.onSoundVolume = [&](int v) {
            if (v <= 0) s2ZeroVolCount++;
        };
        if (!rtAudio.init(aCfg, &err)) {
            std::cerr << "Regression M init failed: " << err << "\n";
            return 1;
        }
        rtAudio.boot(480, 320);
        auto tapA = [&](int x, int y, int frames) {
            rtAudio.queueTouchEvent("down", x, y);
            rtAudio.tickFrame(50.0);
            rtAudio.queueTouchEvent("up", x, y);
            for (int i = 0; i < frames; ++i) rtAudio.tickFrame(50.0);
        };
        for (int i = 0; i < 150; ++i) rtAudio.tickFrame(50.0);
        tapA(240, 200, 140);
        tapA(240, 260, 100);
        if (s2PlayCount == 0 || s2ZeroVolCount > 0) {
            std::cerr << "Regression M: restart boot audio silent or muted! plays=" << s2PlayCount
                      << " zeroVol=" << s2ZeroVolCount << "\n";
            return 1;
        }
        s2PlayCount = 0;
        s2NonAmbienceBgmPlays = 0;
        if (!rtAudio.loadStateFromFile(statePath)) {
            std::cerr << "Regression M: loadStateFromFile failed!\n";
            return 1;
        }
        if (s2PlayCount == 0 || s2ZeroVolCount > 0 || s2NonAmbienceBgmPlays > 2) {
            std::cerr << "Regression M: loadStateFromFile audio restore invalid! plays=" << s2PlayCount
                      << " bgmPlays=" << s2NonAmbienceBgmPlays << " zeroVol=" << s2ZeroVolCount << "\n";
            return 1;
        }
        std::cout << "Audio restart/load verified: plays=" << s2PlayCount
                  << " bgmPlays=" << s2NonAmbienceBgmPlays << " zeroVol=" << s2ZeroVolCount << "\n";
    }

    // Regression N: PARTY_nSize 1-byte readU8 (immune to negative adjacent BSS bytes), Pause menu char skill sync, Page B assign
    {
        uint32_t szAddr = rt.hooks->sym("PARTY_nSize");
        uint32_t pCharAddr = rt.hooks->sym("PARTY_pChar");
        uint32_t menuIdxAddr = rt.hooks->sym("PARTY_nMenuIndex");
        uint32_t shortcutIdxAddr = rt.hooks->sym("PLAYER_nShortcutIndex");
        uint32_t shortcutBarAddr = rt.hooks->sym("PLAYER_ShortcutBar");
        uint32_t stateAddr = rt.hooks->sym("STATE_nState");
        uint32_t gsAddr = rt.hooks->sym("GAMESTATE_nState");
        if (!szAddr || !pCharAddr || !menuIdxAddr || !shortcutIdxAddr || !shortcutBarAddr || !stateAddr || !gsAddr) {
            std::cerr << "Regression N: missing party/shortcut symbols!\n";
            return 1;
        }
        uint32_t savedSzWord = rt.cpu->readU32(szAddr);
        uint32_t savedP1 = rt.cpu->readU32(pCharAddr + 4u);
        uint8_t savedMenuIdx = rt.cpu->readU8(menuIdxAddr);
        uint8_t savedShortcutIdx = rt.cpu->readU8(shortcutIdxAddr);
        int16_t savedState = rt.cpu->readS16(stateAddr);
        int32_t savedGs = rt.cpu->readS32(gsAddr);

        // Set PARTY_nSize = 2 with 0xFF in adjacent bytes +1..+3 (readS32 would be negative!)
        rt.cpu->writeU8(szAddr, 2u);
        rt.cpu->writeU8(szAddr + 1u, 0xffu);
        rt.cpu->writeU8(szAddr + 2u, 0xffu);
        rt.cpu->writeU8(szAddr + 3u, 0xffu);
        uint32_t p0 = rt.cpu->readU32(pCharAddr);
        rt.cpu->writeU32(pCharAddr + 4u, p0);

        party.syncFromRuntime(rt, db, true);
        if (party.state().partySize != 2 || !party.state().members[1].present) {
            std::cerr << "Regression N: PARTY_nSize 1-byte read failed! partySize=" << party.state().partySize
                      << " m1.present=" << party.state().members[1].present << "\n";
            return 1;
        }
        if (!rt.hooks->switchPartyMember(1)) {
            std::cerr << "Regression N: switchPartyMember(1) failed with 0xFF adjacent BSS bytes!\n";
            return 1;
        }

        // Verify Page B assignShortcutSkill writes to slot 6 + slot0to5 (= 8), not 2
        rt.cpu->writeU16(stateAddr, 7);
        rt.cpu->writeU32(gsAddr, 5); // Pause Skill tab
        rt.cpu->writeU8(menuIdxAddr, 1u);
        rt.cpu->writeU8(shortcutIdxAddr, 6u); // Page B
        rt.cpu->writeU8(shortcutBarAddr + 8u * 12u, 0u);
        if (!rt.hooks->assignShortcutSkill(2, 0x0001u)) {
            std::cerr << "Regression N: assignShortcutSkill failed!\n";
            return 1;
        }
        if (rt.cpu->readU8(shortcutBarAddr + 8u * 12u) == 0u) {
            std::cerr << "Regression N: Page B assignShortcutSkill(2) did not write to slot 8!\n";
            return 1;
        }

        rt.cpu->writeU32(szAddr, savedSzWord);
        rt.cpu->writeU32(pCharAddr + 4u, savedP1);
        rt.cpu->writeU8(menuIdxAddr, savedMenuIdx);
        rt.cpu->writeU8(shortcutIdxAddr, savedShortcutIdx);
        rt.cpu->writeU16(stateAddr, savedState);
        rt.cpu->writeU32(gsAddr, savedGs);
        std::cout << "Regression N (PARTY_nSize u8 + Page B assign) passed!\n";
    }

    // Regression O: 1st-screen hover coverage (isInSkillEquipMode enum, exact button visual rect, NPC tasks, Portrait tabs, Store)
    {
        uint32_t uiViewAddr = rt.hooks->sym("g_uiView");
        uint32_t stateAddr = rt.hooks->sym("STATE_nState");
        uint32_t gsAddr = rt.hooks->sym("GAMESTATE_nState");
        uint32_t popOnAddr = rt.hooks->sym("POPUPMSG_bOn");
        uint32_t popTypeAddr = rt.hooks->sym("POPUPMSG_nType");
        uint32_t popupAddr = rt.hooks->sym("popup");
        uint32_t npcPopupAddr = rt.hooks->sym("NPCPopup");
        uint32_t npcCntAddr = rt.hooks->sym("NPCTASKLIST_nCount");
        uint32_t npcIdxAddr = rt.hooks->sym("NPCTASKLIST_nIndex");
        uint32_t partySzAddr = rt.hooks->sym("PARTY_nSize");
        if (!uiViewAddr || !stateAddr || !gsAddr || !popOnAddr || !popTypeAddr || !popupAddr ||
            !npcPopupAddr || !npcCntAddr || !npcIdxAddr || !partySzAddr) {
            std::cerr << "Regression O: missing UI/popup symbols!\n";
            return 1;
        }

        int32_t savedUiState = rt.cpu->readS32(uiViewAddr);
        int16_t savedState = rt.cpu->readS16(stateAddr);
        int32_t savedGs = rt.cpu->readS32(gsAddr);
        uint8_t savedPopOn = rt.cpu->readU8(popOnAddr);
        uint8_t savedPopType = rt.cpu->readU8(popTypeAddr);
        uint8_t savedNpcCnt = rt.cpu->readU8(npcCntAddr);
        uint8_t savedNpcIdx = rt.cpu->readU8(npcIdxAddr);
        uint8_t savedPartySz = rt.cpu->readU8(partySzAddr);

        // 1. TouchUIView_SetState enum: 4=Party (false), 12=SkillEquip (true)
        rt.cpu->writeU32(uiViewAddr, 4);
        if (rt.hooks->isInSkillEquipMode()) {
            std::cerr << "Regression O: uiViewState==4 (Party) wrongly treated as SkillEquip!\n";
            return 1;
        }
        rt.cpu->writeU32(uiViewAddr, 12);
        if (!rt.hooks->isInSkillEquipMode()) {
            std::cerr << "Regression O: uiViewState==12 (SkillEquip) not detected!\n";
            return 1;
        }

        // 2. Exact visual sprite rect for POPUPMSG OK button (popup + 120 -> locPtr->w=96, h=28)
        rt.cpu->writeU16(stateAddr, 7);
        rt.cpu->writeU32(gsAddr, 2);
        rt.cpu->writeU8(popOnAddr, 1u);
        rt.cpu->writeU8(popTypeAddr, 0u);
        uint32_t heapLoc = rt.libc->mallocGuest(16u);
        rt.cpu->writeU32(heapLoc + 8u, 96u);
        rt.cpu->writeU32(heapLoc + 12u, 28u);
        uint32_t savedBtnX = rt.cpu->readU32(popupAddr + 120u);
        uint32_t savedBtnY = rt.cpu->readU32(popupAddr + 124u);
        uint32_t savedBtnLoc = rt.cpu->readU32(popupAddr + 128u);
        rt.cpu->writeU32(popupAddr + 120u, 192u);
        rt.cpu->writeU32(popupAddr + 124u, 221u);
        rt.cpu->writeU32(popupAddr + 128u, heapLoc);
        GameUiSnapshot popSnap = rt.readGameUiSnapshot();
        if (popSnap.widgets.empty() || popSnap.widgets[0].width != 96 || popSnap.widgets[0].height != 28) {
            std::cerr << "Regression O: POPUPMSG OK visual rect mismatch! count=" << popSnap.widgets.size() << "\n";
            return 1;
        }
        rt.cpu->writeU32(popupAddr + 120u, savedBtnX);
        rt.cpu->writeU32(popupAddr + 124u, savedBtnY);
        rt.cpu->writeU32(popupAddr + 128u, savedBtnLoc);
        rt.cpu->writeU8(popOnAddr, 0u);

        // 3. NPCPopup with NPCTASKLIST_nCount == 1 exposes task row 0 BEFORE CLOSE
        rt.cpu->writeU32(gsAddr, 14);
        rt.cpu->writeU8(npcCntAddr, 1u);
        rt.cpu->writeU8(npcIdxAddr, 0u);
        uint32_t taskRect = npcPopupAddr + 4u * 44u + 132u;
        uint32_t savedTR[6];
        for (uint32_t k = 0; k < 6; ++k) savedTR[k] = rt.cpu->readU32(taskRect + k * 4u);
        rt.cpu->writeU32(taskRect + 0u, 150u);
        rt.cpu->writeU32(taskRect + 4u, 330u);
        rt.cpu->writeU32(taskRect + 8u, 140u);
        rt.cpu->writeU32(taskRect + 12u, 160u);
        rt.cpu->writeU32(taskRect + 16u, 180u);
        rt.cpu->writeU32(taskRect + 20u, 20u);
        GameUiSnapshot npcSnap = rt.readGameUiSnapshot();
        if (npcSnap.widgets.empty() || npcSnap.widgets[0].npcTaskRow != 0) {
            std::cerr << "Regression O: NPCPopup task row 0 not exposed first!\n";
            return 1;
        }
        rt.hooks->setNpcTaskIndex(0);
        for (uint32_t k = 0; k < 6; ++k) rt.cpu->writeU32(taskRect + k * 4u, savedTR[k]);

        // 4. Pause Status includes AI SETTING, Pause Equip includes portrait tabs, Store activates menuCursorActive
        rt.cpu->writeU8(npcCntAddr, 0u);
        rt.cpu->writeU32(gsAddr, 3);
        rt.cpu->writeU32(uiViewAddr, 1);
        GameUiSnapshot statusSnap = rt.readGameUiSnapshot();
        bool hasAiBtn = false;
        for (const auto& w : statusSnap.widgets) {
            if (w.centerX == 100 && w.centerY == 230 && w.width == 120) hasAiBtn = true;
        }
        if (!hasAiBtn || !statusSnap.menuCursorActive) {
            std::cerr << "Regression O: Pause Status AI SETTING button missing!\n";
            return 1;
        }

        // Real end-to-end Pause Skill & Status portrait tabs from libgame.so (0x15a128)
        rt.cpu->writeU32(uiViewAddr, savedUiState);
        rt.cpu->writeU16(stateAddr, savedState);
        rt.cpu->writeU32(gsAddr, savedGs);
        uint32_t pCharAddr = rt.hooks->sym("PARTY_pChar");
        uint32_t menuIdxAddr = rt.hooks->sym("PARTY_nMenuIndex");
        uint32_t savedP1 = rt.cpu->readU32(pCharAddr + 4u);
        uint8_t savedMenuIdx = rt.cpu->readU8(menuIdxAddr);
        rt.cpu->writeU8(partySzAddr, 2u);
        rt.cpu->writeU32(pCharAddr + 4u, rt.cpu->readU32(pCharAddr));
        rt.cpu->writeU8(menuIdxAddr, 0u);

        rt.hooks->triggerMenu();
        for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
        tap(203, 283, 12); // Skill tab (always unlocked)
        GameUiSnapshot skillSnap = rt.readGameUiSnapshot();
        std::vector<UiControlWidget> skillPortTabs;
        for (const auto& w : skillSnap.widgets) {
            if (w.centerX >= 390 && w.centerY < 260) skillPortTabs.push_back(w);
        }
        if (skillSnap.uiViewState != 3 || skillPortTabs.size() < 2) {
            uint32_t pb = rt.elf.base + 0x15a128u;
            std::cerr << "Regression O: Pause Skill missing real portrait tabs! count=" << skillPortTabs.size()
                      << " st=" << skillSnap.state << " gs=" << skillSnap.gameState << " ui=" << skillSnap.uiViewState
                      << " raw0=[" << rt.cpu->readS32(pb) << "," << rt.cpu->readS32(pb+4) << "," << rt.cpu->readS32(pb+8) << "," << rt.cpu->readS32(pb+12) << "]"
                      << " raw1=[" << rt.cpu->readS32(pb+16) << "," << rt.cpu->readS32(pb+20) << "," << rt.cpu->readS32(pb+24) << "," << rt.cpu->readS32(pb+28) << "]\n";
            return 1;
        }
        tap(skillPortTabs[1].centerX, skillPortTabs[1].centerY, 12);
        if (rt.cpu->readU8(menuIdxAddr) != 1u) {
            std::cerr << "Regression O: tapping Skill portrait tab 1 did not switch PARTY_nMenuIndex to 1! got="
                      << static_cast<int>(rt.cpu->readU8(menuIdxAddr)) << "\n";
            return 1;
        }
        tap(skillPortTabs[0].centerX, skillPortTabs[0].centerY, 12);
        if (rt.cpu->readU8(menuIdxAddr) != 0u) {
            std::cerr << "Regression O: tapping Skill portrait tab 0 did not switch PARTY_nMenuIndex to 0! got="
                      << static_cast<int>(rt.cpu->readU8(menuIdxAddr)) << "\n";
            return 1;
        }

        tap(61, 283, 12); // Status tab
        GameUiSnapshot stSnap = rt.readGameUiSnapshot();
        std::vector<UiControlWidget> stPortTabs;
        for (const auto& w : stSnap.widgets) {
            if (w.centerX >= 390 && w.centerY < 260) stPortTabs.push_back(w);
        }
        if (stSnap.uiViewState != 1 || stPortTabs.size() < 2) {
            std::cerr << "Regression O: Pause Status missing real portrait tabs! count=" << stPortTabs.size() << "\n";
            return 1;
        }
        std::cout << "Real portrait tabs verified: Skill tab0=(" << skillPortTabs[0].centerX << "," << skillPortTabs[0].centerY
                  << ") tab1=(" << skillPortTabs[1].centerX << "," << skillPortTabs[1].centerY << ") switch 0->1->0 OK!\n";
        rt.triggerSafeBack();
        for (int i = 0; i < 10; ++i) rt.tickFrame(50.0);
        rt.cpu->writeU32(pCharAddr + 4u, savedP1);
        rt.cpu->writeU8(menuIdxAddr, savedMenuIdx);

        // Store (gameState == 16)
        uint32_t storeBase = rt.elf.base + 0x14ddfcu;
        uint32_t savedStore[4];
        for (uint32_t k = 0; k < 4; ++k) savedStore[k] = rt.cpu->readU32(storeBase + k * 4u);
        rt.cpu->writeU32(storeBase + 0u, 20u); rt.cpu->writeU32(storeBase + 4u, 50u);
        rt.cpu->writeU32(storeBase + 8u, 52u); rt.cpu->writeU32(storeBase + 12u, 82u);
        rt.cpu->writeU32(gsAddr, 16);
        GameUiSnapshot storeSnap = rt.readGameUiSnapshot();
        if (!storeSnap.menuCursorActive || storeSnap.widgets.empty()) {
            std::cerr << "Regression O: Store menuCursorActive=false or widgets empty!\n";
            return 1;
        }
        for (uint32_t k = 0; k < 4; ++k) rt.cpu->writeU32(storeBase + k * 4u, savedStore[k]);

        rt.cpu->writeU32(uiViewAddr, savedUiState);
        rt.cpu->writeU16(stateAddr, savedState);
        rt.cpu->writeU32(gsAddr, savedGs);
        rt.cpu->writeU8(popOnAddr, savedPopOn);
        rt.cpu->writeU8(popTypeAddr, savedPopType);
        rt.cpu->writeU8(npcCntAddr, savedNpcCnt);
        rt.cpu->writeU8(npcIdxAddr, savedNpcIdx);
        rt.cpu->writeU8(partySzAddr, savedPartySz);
        std::cout << "Regression O (1st-screen hover + exact visual rects) passed!\n";
    }

    int unhandledJni = 0;
    for (const auto& l : logs) {
        if (l.find("Unhandled call") != std::string::npos) {
            std::cerr << "  " << l << "\n";
            unhandledJni++;
        }
    }
    if (unhandledJni > 0) {
        std::cerr << "Found " << unhandledJni << " unhandled JNI calls!\n";
        return 1;
    }

    std::cout << "ALL C++ HLE FULL-GAME SMOKE TESTS PASSED!\n";
    return 0;
}
