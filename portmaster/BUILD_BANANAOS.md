# Build & Deploy Guide — Anbernic RG DS Plus (BananaOS / PortMaster)

The **`inotia3_rgds.aarch64`** binary is cross-compiled via Docker (`debian:bookworm-slim` + `g++-aarch64-linux-gnu`) with `-mcpu=cortex-a55 -flto=auto` tuned for the RK3566 SoC.

---

## 1. Build `inotia3_rgds.aarch64` via Docker

From PowerShell or bash inside `re_rgds`:

```powershell
docker build -f portmaster/Dockerfile.aarch64 -t inotia3-aarch64 .
docker run --rm -v "${PWD}\engine:/work" inotia3-aarch64
```

Compiled binary output:
`engine/build-aarch64/inotia3_rgds`

*(Depends only on `libSDL2-2.0.so.0`, `libSDL2_mixer-2.0.so.0`, and `libc.so.6` — `libstdc++`, `libgcc`, and `libz` are statically linked.)*

---

## 2. Deploy to BananaOS SD Card (PortMaster)

Copy the launcher, compiled binary, and your **own legally obtained** *Inotia 3* Android APK files into the PortMaster `ports/` directory (`/roms/ports/` or `/userdata/roms/ports/`):

```text
ports/
├── Inotia3.sh                      <-- Unix LF (\n)
└── inotia3/
    ├── port.json
    ├── inotia3_rgds.aarch64        <-- Compiled AArch64 ELF binary
    ├── hle/
    │   ├── libgame.so              <-- User-supplied from your APK
    │   ├── game_assets.bin         <-- User-supplied packed APK assets
    │   └── game_assets.json        <-- User-supplied asset manifest
    └── game_res/                   <-- User-supplied unpacked 464 asset files
```

Make sure the launcher and binary are executable if copied over SSH/SFTP:
```sh
chmod +x /roms/ports/Inotia3.sh /roms/ports/inotia3/inotia3_rgds.aarch64
```

---

## 3. RG DS Plus Controls

### Exploration / Field
- **D-Pad / Left Analog:** Move character
- **A:** Basic attack / interact
- **B:** Back / dismiss popup
- **X / Y / L1:** Cast bound Shortcut Slots (`Slot 1–6`)
- **R1:** Toggle Shortcut Page (`Page A` ↔ `Page B`)
- **L2:** Cycle active party member
- **R2:** Swap Top & Bottom screens (enables direct touch on top-screen game view)
- **START:** Open Pause Menu
- **SELECT + R1:** Cycle Fast-Forward (`1x` / `2x` / `3x`)
- **START + SELECT:** Exit to PortMaster

### Menus, Popups, Shop, & Cutscenes (Top Screen Hover Cursor)
- **D-Pad / Left Analog:** Move 1st-screen hover cursor across buttons, tabs, portrait switches, NPC tasks, and shop/mixture slots
- **A:** Confirm / click hovered button
- **B:** Back / close popup
- **L1 / R1 (in Pause Menu):** Switch Pause tabs (`Status` – `System`)

### Bottom Touchscreen (`1024×768`)
- **Command Deck:** Live interactive minimap (tap to walk), 3 party member cards (tap to switch leader), 6 skill/item shortcut slots with live cooldowns, Page A/B toggle, `Bind` mode (`X` / `Y` / `L1`), `Map`, `Menu`, `1x/2x/3x` speed, and 4-slot Quick Save/Load/Delete.
- **Pause Deck:** Direct Skill-to-Slot binding across party characters + Page A/B + 4-slot Quick Save/Load/Delete.
- **Cutscene Deck:** `Next Dialog`, `Skip Cutscene`, `Speed`, and 4-slot Quick Save/Load/Delete.
