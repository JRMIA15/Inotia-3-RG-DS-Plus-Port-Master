# Inotia 3: Children of Carnia — RG DS Plus (BananaOS / PortMaster)

A native AArch64 C++17 + SDL2 cleanroom High-Level Emulation (HLE) compatibility runtime for running **Inotia 3: Children of Carnia** on the **Anbernic RG DS Plus** (RK3566 Cortex-A55, BananaOS / PortMaster), featuring native dual-panel Linux DRM/KMS rendering, a dedicated 1024×768 bottom touchscreen Command Deck, and full controller navigation.

> **Legal Notice & Copyright Disclaimer**
>
> - This repository contains **zero copyrighted game files, binaries, sprites, maps, text data, or audio**.
> - To run this port, you must **legally own *Inotia 3: Children of Carnia*** and supply your own extracted Android APK files (`libgame.so` and original game assets).
> - *Inotia 3: Children of Carnia* and all related trademarks, characters, artwork, music, and proprietary assets are the sole property of **Com2uS Corp.**
> - This is an independent community compatibility & preservation project and is **not** affiliated with, endorsed by, or sponsored by Com2uS Corp.

---

## Features

- **Native Dual-Screen Linux DRM/KMS (`DSI-1` + `DSI-2`):** Direct double-buffered page-flipping on BananaOS with wake/lid-close backlight & DPMS recovery, plus desktop single-window SDL2 fallback.
- **ARMv5/Thumb + GLES 1.1 + JNI/libc HLE Runtime:** Executes the original Android `libgame.so` with native C++ accelerators (`SPR_Draw`, zlib/LZMA, CRC32), GLES1 MVP/texture caching, and 1:1 normal/flipped sprite fast paths.
- **RK3566 Cortex-A55 Tuned:** Cross-compiled with `-mcpu=cortex-a55 -flto=auto`, adaptive timer pacing, and dirty-hash bottom-HUD redraws.
- **1024×768 Bottom Touchscreen Decks (Zero Mirroring) & Top-Screen Bezel HUD:**
  - **Top-Screen Carnia Bezel HUD:** Displays `LV.<N>`, hero name, framed EXP progress bar, and `EXP %` in the bottom bezel strip (`y = 746..764`) without covering gameplay pixels.
  - **Command Deck:** Live interactive minimap (tap to walk), 3-member party cards (live HP/MP, `Lv.<N>`, framed EXP bar, critical HP alert, tap to switch), 6 skill/item shortcut slots with live cooldown overlays and real-time item counters (`xN` / `x0`), `Page A / Page B` toggle, `X / Y / L1` button binding, `1x / 2x / 3x` Fast-Forward, and 4-slot Quick Save/Load/Delete.
  - **Pause Deck:** Direct skill-to-slot binding synced to the currently selected party member/mercenary (`Page A` & `Page B`), Pause tabs, and 4-slot Quick Save/Load.
  - **Cutscene Deck:** Clean top-screen cutscene focus with dedicated `Next Dialog`, `Skip Cutscene`, `Speed`, and save controls below.
- **Universal 1st-Screen Hover Cursor:** Full D-Pad / Analog navigation across all top-screen menus (`Status` through `System`), character portrait tabs (`Status`/`Equip`/`Skill`/`Party`), `Shop` & `Mixture` screens, `NPCPopup` task rows, and `OK`/`Yes`/`No`/`Close` popups with sprite-accurate bounds.
- **Instant Screen Swap (`R2`):** Swaps Top & Bottom screens so you can use direct touch on the game screen whenever desired.
- **Audio & Save Persistence:** `SDL2_mixer` BGM/SFX with automatic BananaOS suspend/wake & PortMaster restart recovery, plus persistent native `save*.dat` files and 4 compressed `state*.sav` slots.

---

## Controls (RG DS Plus)

| Input | Exploration (Field) | Menus / Shop / Popups / Cutscenes |
| :--- | :--- | :--- |
| **D-Pad / Left Analog** | Move character | Move 1st-screen hover cursor / NPC task row |
| **A** | Basic attack / interact | Confirm / click hovered button |
| **B** | Back / dismiss popup | Back / close popup |
| **X / Y / L1** | Cast bound Shortcut Slots | *(Pause)* `L1`/`R1` switch Pause tabs |
| **R1** | Toggle `Page A` ↔ `Page B` | *(Pause)* Next Pause tab |
| **L2** | Cycle active party member | — |
| **R2** | Swap Top & Bottom screens | Swap Top & Bottom screens |
| **START** | Open Pause Menu | Resume game (from Pause Menu) |
| **SELECT + R1** | Cycle Fast-Forward (`1x`/`2x`/`3x`) | Cycle Fast-Forward (`1x`/`2x`/`3x`) |
| **START + SELECT** | Exit to PortMaster | Exit to PortMaster |

---

## Building from Source

### 1. Cross-Compile `inotia3_rgds.aarch64` (Docker)

```powershell
cd re_rgds
docker build -f portmaster/Dockerfile.aarch64 -t inotia3-aarch64 .
docker run --rm -v "${PWD}\engine:/work" inotia3-aarch64
```

Output binary: `engine/build-aarch64/inotia3_rgds`

### 2. Run Host Verification Tests (Requires Your Own Legal APK Assets)

With `libgame.so`, `game_assets.bin`, `game_assets.json`, and `game_res/` placed in a local test directory:

```bash
cmake -S engine -B build_x86 -DCMAKE_BUILD_TYPE=Release -DBUILD_HLE_TEST=ON -DBUILD_SDL_APP=OFF
cmake --build build_x86 -j4 --target inotia3_hle_test inotia3_ui_preview
./build_x86/inotia3_hle_test <hle_dir> <game_res_dir> <out_dir>
./build_x86/inotia3_ui_preview <hle_dir> <game_res_dir> <out_dir>
```

---

## PortMaster / BananaOS Installation

Copy `portmaster/Inotia3.sh`, `portmaster/inotia3/port.json`, your compiled `inotia3_rgds.aarch64`, and your **own legally obtained** APK files onto your BananaOS SD card:

```text
ports/
├── Inotia3.sh                      (Unix LF line endings)
└── inotia3/
    ├── port.json
    ├── inotia3_rgds.aarch64        (compiled from engine/)
    ├── hle/
    │   ├── libgame.so              (user-supplied from your APK)
    │   ├── game_assets.bin         (user-supplied packed APK assets)
    │   └── game_assets.json        (user-supplied asset manifest)
    └── game_res/                   (user-supplied unpacked game_res/)
```

Ensure executable permissions on the device:
```sh
chmod +x /roms/ports/Inotia3.sh /roms/ports/inotia3/inotia3_rgds.aarch64
```

See [portmaster/BUILD_BANANAOS.md](portmaster/BUILD_BANANAOS.md) for detailed build and deployment instructions.

---

## Repository Layout

- [`engine/`](engine/) — C++17 HLE core (`ArmCpu`, `Gles1Hle`, `LibcHle`, `JniHle`, native accelerators, game hooks), RG DS Plus dual-screen DRM/SDL2 frontend, and C++ test suite (`inotia3_hle_test`, `inotia3_ui_preview`)
- [`portmaster/`](portmaster/) — PortMaster launch script (`Inotia3.sh`), `port.json`, `gamelist.xml`, `Dockerfile.aarch64`, and BananaOS build guide
- [`tools/`](tools/) — Node.js cleanroom asset/ELF inspection & verification scripts
- [`docs/`](docs/) — Reverse-engineered architecture, JNI contract, asset format, and UI design documentation

---

## Credits & License

- See [CREDITS.md](CREDITS.md) for full third-party open-source attributions and IP notices.
- Original code in this repository is licensed under the [MIT License](LICENSE).
