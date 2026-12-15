# Arsitektur Porting Inotia 3 untuk Anbernic RG DS Plus + BananaOS

Dokumen ini merancang port **Inotia 3 (`v1.4.5`)** untuk **Anbernic RG DS Plus** yang menjalankan **BananaOS (BananaLinux)**.

---

## 1. Spesifikasi Target (Anbernic RG DS Plus + BananaOS)

- **SoC / CPU:** Rockchip RK3568, Quad-core ARM Cortex-A55 (`aarch64`, hingga 2.0 GHz)
- **GPU:** ARM Mali-G52 2EE (OpenGL ES 2.0 / 3.x)
- **RAM:** 1 GB LPDDR4
- **Layar Ganda:** Dual 4.3" IPS OCA, resolusi **1024 × 768** per layar (rasio 4:3)
  - Layar Atas: non-touch (utama untuk gameplay)
  - Layar Bawah: multi-touch kapasitif + stylus bawaan
- **Kontrol Fisik:** 1× Analog kiri, D-Pad, A/B/X/Y, L1/R1, L2/R2, Start/Select, Hall lid switch
- **OS:** BananaOS (Buildroot Linux `aarch64`, init BusyBox, rootfs read-only, mendukung **PortMaster** lewat App Store bawaan)

---

## 2. Perbandingan Dua Jalur Porting

| Aspek | **Path A: Rewrite Engine C++17 + SDL2 (`aarch64`)** *(Direkomendasikan)* | **Path B: `so_loader` + `FalsoJNI` (`armhf` 32-bit)** |
|---|---|---|
| **Arsitektur Binary** | Native `aarch64` penuh (cocok langsung dengan BananaOS) | Butuh `armhf` 32-bit (`CONFIG_COMPAT` kernel + `ld-linux-armhf.so.3` + Mesa/Mali 32-bit) |
| **Ketergantungan `libgame.so`** | Tidak dipakai saat runtime (hanya sebagai referensi logika) | Memuat `libgame.so` + butuh `Bionic` & `GLESv1_CM` shim |
| **Dual-Screen RG DS Plus** | **Native 2 layar** (gameplay di atas, HUD/minimap/touch di bawah) | Hanya 1 layar (seluruh UI & D-pad virtual menempel di canvas 480×320) |
| **Konsumsi RAM (limit 1 GB)** | Sangat ringan (~20–40 MB) | Ringan (~40–60 MB), tapi butuh ruang runtime `armhf` |
| **Status Saat Ini** | Aset & format **100% sudah terbongkar**, fondasi C++17 siap | Perlu cek dukungan `armhf` di BananaOS dulu |

### Perintah Cek Prasyarat BananaOS via SSH (Jika Ingin Uji Path B)
```sh
uname -a
ls /lib/ld-linux* /usr/lib32 2>/dev/null
find /usr/lib* -name "libGLES*" -o -name "libSDL2*" 2>/dev/null
```

---

## 3. Desain Resolusi & Dual-Screen (Path A)

Berdasarkan disassembly `jSetOriginalSize` (`0x59bdd`) di `libgame.so` dan ukuran tile `16×16` di `i_tile.dat`:
- **Canvas Asli Game:** **480 × 320** (`30 × 20` tile berukuran `16×16` px), format warna internal `16-bit RGB565` (`jGetBPP = 16`).
- **Scaling Ideal untuk Layar RG DS Plus (`1024 × 768`):**
  1. **Mode Integer 2× (Expanded 4:3 Viewport — Direkomendasikan):** render **512 × 384** (`32 × 24` tile) lalu upscale integer **2×** tepat menjadi **1024 × 768** tanpa distorsi piksel dan tanpa bar hitam.
  2. **Mode Klasik 2× Letterbox:** render tepat `480 × 320` dan upscale integer **2×** menjadi **960 × 640** di tengah layar `1024 × 768`.

### Pembagian 2 Layar Ala Nintendo DS
- **Layar Atas (`1024 × 768`):**
  - Viewport dunia game murni (map 9 layer, karakter, party AI, monster, efek skill, damage numbers) **tanpa** D-pad virtual dan **tanpa** tombol sentuh yang menutupi layar.
- **Layar Bawah (`1024 × 768`, Multi-Touch + Stylus):**
  - **Minimap live** (menampilkan grid collision `0x8000`, posisi karakter, titik portal warp, dan daftar portal tujuan).
  - **Status Party & Quick-Slot Skill/Potion** (bisa disentuh langsung dengan jari atau stylus).
  - **Tab Menu Cepat:** Inventory, Equipment, Skill Tree, Quest Log, Map Selector / World Map (`worldmap.png` + `worldmap_focus.pngi`).

---

## 4. Mapping Kontrol Fisik RG DS Plus

| Input RG DS Plus | Aksi Inotia 3 |
|---|---|
| **D-Pad / Analog Kiri** | Gerak karakter 8-arah (atau geser kamera pada viewer) |
| **A** | Serangan dasar / Interaksi NPC / Konfirmasi menu |
| **B** | Kembali / Batal / Dash atau Dodge |
| **X / Y / L1 / R1** | 4 Skill Quick-Slot aktif (halaman 1; tahan **L2** untuk halaman 2) |
| **L1 / R1 (di Menu / Viewer)** | Ganti tab menu / ganti map |
| **R2** | Ganti target musuh / ganti anggota party aktif |
| **Start** | Menu utama / Pause / Save |
| **Select** | Toggle overlay Minimap / Info Debug |
| **Touchscreen Bawah** | Tap minimap, skill slot, item slot, inventory drag/equip via stylus |

---

## 5. Roadmap Implementasi Bertahap

1. **Fase 1 — Asset Pipeline & Loader *(Selesai)*:**
   - Unpacker LZMA1 Com2uS + parser `pngi`, `m*.dat`, `map.dat`, `game.dat`, `memorytext*.dat`, `i_*.dat`, `font.fnt`.
2. **Fase 2 — Vertical Slice C++17 + SDL2 *(Fondasi dibuat di `re_rgds/engine/`)*:**
   - Load langsung dari `game_res/*.dat.jpg` / `*.png.jpg`, render peta `m0..m220` + sprite ke layar ganda SDL2 + kontrol gamepad/stylus.
3. **Fase 3 — Skema Tabel `game.dat` & Sistem RPG:**
   - Reverse-engineer tabel 0..87 dari `EXCELDATA_Create` & `GAMESTATE_*` di `libgame.so` (kelas, skill, item, monster, AI party, quest scripts).
4. **Fase 4 — Audio (`SDL2_mixer` + 180 `.ogg.jpg`) & Save File (`save%d.dat`):**
   - Putar BGM/SFX dari `game_res/*.ogg.jpg` dan kompatibilitas save slot lokal di SD card BananaOS.
