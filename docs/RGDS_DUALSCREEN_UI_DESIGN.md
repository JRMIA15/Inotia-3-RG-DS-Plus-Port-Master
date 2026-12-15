# Desain Dual-Screen Native & Tactical Skill Wheel (Anbernic RG DS Plus)

Dokumen ini mendokumentasikan rancangan UI dan kontrol yang diimplementasikan di `re_rgds/engine/` untuk **Anbernic RG DS Plus + BananaOS** (Dual 4.3" `1024×768` IPS, layar bawah multi-touch + stylus).

---

## 1. Layar Atas (`1024×768`) — Fokus 100% ke Gameplay
- **Resolusi Internal:** `512×384` (`32×24` tile `16×16`) di-upscale integer **2×** tepat menjadi `1024×768`.
- **Tanpa HUD permanen / virtual D-pad:** Seluruh bar HP/MP, minimap, party, dan tombol skill dipindah ke layar bawah.
- **Elemen overlay layar atas hanya muncul sementara:**
  - Toast nama map singkat (hilang otomatis dalam 2,4 detik saat pindah map).
  - Toast aksi cast skill singkat (1,6 detik).
  - **Tactical Radial Skill Wheel** (hanya muncul saat tombol **L1** ditahan).

---

## 2. Layar Bawah (`1024×768`, Touchscreen + Stylus) — Tactical Command Deck
Dibagi menjadi 3 zona besar ramah jari & stylus (`hud_bottom.hpp/.cpp`):
1. **Zona Kiri-Atas (Minimap & Kontrol Map):**
   - Live minimap (`m*.dat`) menampilkan area berjalan/terhalang, posisi 3 anggota party, titik portal warp, dan kotak kamera. Tap/geser minimap untuk inspeksi map.
   - Tombol sentuh: `[< MAP]`, `[MAP >]`, dan `[MODE:PLAY / MODE:CAM]`.
2. **Zona Kanan-Atas (Party Switcher — 3 Kartu):**
   - Menampilkan 3 anggota party (`Barbarian`, `Priest`, `Arch Mage` dari `CHARCLASSBASE`) lengkap dengan level, bar HP/MP, dan angka aktual.
   - **Tap kartu** langsung mengganti kontrol pemimpin party secara instan.
3. **Zona Bawah (8 Tombol Skill & Potion Touch — 2×4):**
   - 6 skill aktif asli per class (diambil dari `SKILLTRAINBASE` + `ACTDATABASE`) + `HP Potion` (`+80 HP`) + `MP Potion` (`+50 MP`).
   - Menampilkan ikon, nama skill, biaya MP, status & bar cooldown langsung, serta **tap untuk instant cast**.
   - Ketika **Tactical Wheel (L1)** menyorot sektor tertentu, tombol yang sama di layar bawah ikut menyala emas.

---

## 3. Mekanisme Tactical Radial Skill Wheel (Ala Honkai: Star Rail)
Dirancang khusus untuk gameplay 1 analog kiri di RG DS Plus (`tactical_wheel.hpp/.cpp`):
1. **Tahan `L1`:** Dunia masuk **Slow-Motion `0.15×`** (gerakan, cooldown, dan efek melambat) dan overlay **8-sektor Radial Wheel** muncul di tengah layar atas.
2. **Arahkan Analog Kiri (atau D-Pad):** Menyorot 1 dari 8 sektor skill/potion (`0 = Atas`, searah jarum jam), menampilkan nama skill, biaya MP, atau sisa cooldown di hub tengah.
3. **Cast Skill (2 cara):**
   - Tekan **`A`** sambil mengarahkan analog → langsung cast.
   - Atau langsung **lepas `L1`** (*release-to-cast*) saat sektor tersorot.
4. **Batal / Ganti Party saat Slow-Mo:**
   - Tekan **`B`** untuk membatalkan wheel tanpa cast, atau tekan **`R1`** saat L1 ditahan untuk mengganti anggota party aktif di tengah slow-motion.

---

## 4. Ringkasan Mapping Kontrol Fisik
- **Analog Kiri / D-Pad:** Gerak hero (Normal) / Pilih sektor Radial Skill Wheel (saat tahan `L1`)
- **`A`:** Basic attack (Normal) / Konfirmasi cast skill (saat tahan `L1`)
- **`B`:** Batal wheel (saat tahan `L1`)
- **`X` / `Y`:** Shortcut instan Skill 1 & Skill 2
- **`L1` (Tahan):** Buka Tactical Wheel + Slow-Motion `0.15×` (lepas untuk cast)
- **`R1`:** Pindah map berikutnya (Normal) / Ganti anggota party aktif (saat tahan `L1`)
- **`L2`:** Ganti pemimpin party berikutnya
- **`R2`:** Minum `HP Potion` cepat
- **`Select`:** Toggle Play Mode ↔ Free Camera Inspector
- **`Start + Select`:** Keluar ke menu BananaOS
