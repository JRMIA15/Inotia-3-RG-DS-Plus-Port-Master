# Inotia 3 (`v1.4.5`) `game.dat` 88-Table Schema

Dipetakan langsung dari symbol global `*_pData` (`0x14da48` .. `0x14d790`) di `libgame.so` ke 88 tabel fixed-row pada `game.dat`.

## 1. Daftar Lengkap 88 Tabel `game.dat`

| Idx | Nama Tabel C (`*_pData`) | Rows | Row Size | Total Bytes |
|---:|---|---:|---:|---:|
| 0 | `CHARCLASSBASE` | 6 | 17 B | 108 B |
| 1 | `STATUSINFOBASE` | 7 | 6 B | 48 B |
| 2 | `STATUSASSIGNBASE` | 60 | 1 B | 66 B |
| 3 | `STATUSDICEBASE` | 18 | 24 B | 438 B |
| 4 | `ATTRINITBASE` | 9 | 4 B | 42 B |
| 5 | `PORTRAITBASE` | 53 | 11 B | 589 B |
| 6 | `CHARACTERSTATEBASE` | 22 | 5 B | 116 B |
| 7 | `CHARACTERSTATECHANGEBASE` | 14 | 1 B | 20 B |
| 8 | `CONDITIONBASE` | 26 | 5 B | 136 B |
| 9 | `EXPRESSBASE` | 30 | 2 B | 66 B |
| 10 | `CONSTBASE` | 27 | 2 B | 60 B |
| 11 | `STATUSBASE` | 25 | 6 B | 156 B |
| 12 | `ITEMDATABASE` | 1091 | 17 B | 18553 B |
| 13 | `ITEMCLASSBASE` | 40 | 14 B | 566 B |
| 14 | `ITEMWEAPONBASE` | 42 | 13 B | 552 B |
| 15 | `ITEMDEFENSEBASE` | 12 | 7 B | 90 B |
| 16 | `ITEMGRADEBASE` | 6 | 8 B | 54 B |
| 17 | `ITEMSTATICBASE` | 4 | 4 B | 22 B |
| 18 | `ITEMRECOVERBASE` | 13 | 7 B | 97 B |
| 19 | `ITEMBUFFBASE` | 5 | 3 B | 21 B |
| 20 | `ITEMOPTINFOBASE` | 30 | 11 B | 336 B |
| 21 | `ITEMSTATICOPTBASE` | 1422 | 7 B | 9960 B |
| 22 | `ITEMOPTIONDECISIONBASE` | 5 | 3 B | 21 B |
| 23 | `DEALINFOBASE` | 142 | 8 B | 1142 B |
| 24 | `MIXTUREBASE` | 51 | 29 B | 1485 B |
| 25 | `ACTDATABASE` | 197 | 30 B | 5916 B |
| 26 | `ACTUNITBASE` | 294 | 11 B | 3240 B |
| 27 | `ACTTRANSMITBASE` | 41 | 8 B | 334 B |
| 28 | `BUFFDATABASE` | 68 | 9 B | 618 B |
| 29 | `BUFFUNITBASE` | 93 | 5 B | 471 B |
| 30 | `ACTTRANSMIT_ADDBASE` | 14 | 13 B | 188 B |
| 31 | `SKILLDESCBASE` | 96 | 16 B | 1542 B |
| 32 | `SKILLTRAINBASE` | 96 | 9 B | 870 B |
| 33 | `CHARACTERCOSTUMEGROUPBASE` | 20 | 6 B | 126 B |
| 34 | `CHARACTERCOSTUMEBASE` | 185 | 10 B | 1856 B |
| 35 | `CHARACTERCOSTUMEPALETTEBASE` | 139 | 2 B | 284 B |
| 36 | `IMAGEFILEBASE` | 11 | 3 B | 39 B |
| 37 | `ACTIVEANIMATIONBASE` | 120 | 7 B | 846 B |
| 38 | `ANIMATIONAREABASE` | 48 | 8 B | 390 B |
| 39 | `ANIMATIONTYPEBASE` | 62 | 9 B | 564 B |
| 40 | `ANIMATIONDEFINEBASE` | 433 | 10 B | 4336 B |
| 41 | `MONSTERCOSTUMEBASE` | 108 | 3 B | 330 B |
| 42 | `MONSKILLTYPEBASE` | 49 | 4 B | 202 B |
| 43 | `MONSKILLBASE` | 189 | 9 B | 1707 B |
| 44 | `MONDATABASE` | 493 | 37 B | 18247 B |
| 45 | `QUESTDROPBASE` | 159 | 5 B | 801 B |
| 46 | `NPCFUNCBASE` | 58 | 3 B | 180 B |
| 47 | `NPCINFOBASE` | 536 | 9 B | 4830 B |
| 48 | `NPCFUNCLINKBASE` | 133 | 3 B | 405 B |
| 49 | `NPCDESCBASE` | 184 | 4 B | 742 B |
| 50 | `NPCABILITYBASE` | 219 | 6 B | 1320 B |
| 51 | `MAPFEATUREINFOBASE` | 116 | 4 B | 470 B |
| 52 | `MAPCOLORBASE` | 8 | 16 B | 134 B |
| 53 | `MAPINFOBASE` | 221 | 10 B | 2216 B |
| 54 | `WORLDMAPBASE` | 52 | 9 B | 474 B |
| 55 | `EVTINFOBASE` | 436 | 8 B | 3494 B |
| 56 | `EVTCONDBASE` | 586 | 6 B | 3522 B |
| 57 | `EVTCMDBASE` | 78 | 1 B | 84 B |
| 58 | `EVENTDATABASE` | 12234 | 10 B | 122346 B |
| 59 | `EFFECTINFOBASE` | 109 | 5 B | 551 B |
| 60 | `CHOICEBASE` | 35 | 10 B | 356 B |
| 61 | `QUESTGROUPBASE` | 238 | 3 B | 720 B |
| 62 | `QUESTINFOBASE` | 312 | 32 B | 9990 B |
| 63 | `QUESTLINKBASE` | 155 | 5 B | 781 B |
| 64 | `QUESTCOMPLETEBASE` | 371 | 6 B | 2232 B |
| 65 | `QUESTOBJECTCHANGEBASE` | 18 | 11 B | 204 B |
| 66 | `QUESTPREPAREBASE` | 10 | 4 B | 46 B |
| 67 | `QUESTREWARDBASE` | 308 | 5 B | 1546 B |
| 68 | `QUESTGENBASE` | 46 | 10 B | 466 B |
| 69 | `SYMBOLBASE` | 150 | 2 B | 306 B |
| 70 | `TEXTDATABASE` | 249 | 2 B | 504 B |
| 71 | `DROPINFOBASE` | 12 | 13 B | 162 B |
| 72 | `TIPBASE` | 17 | 6 B | 108 B |
| 73 | `MONSTERDROPBASE` | 308 | 5 B | 1546 B |
| 74 | `DROPMISCBASE` | 143 | 6 B | 864 B |
| 75 | `DROPEVTBASE` | 45 | 8 B | 366 B |
| 76 | `SOUNDEFFECTBASE` | 169 | 2 B | 344 B |
| 77 | `SOUNDBGMBASE` | 13 | 2 B | 32 B |
| 78 | `SOUNDINFOBASE` | 55 | 5 B | 281 B |
| 79 | `PMENUINFOBASE` | 49 | 2 B | 104 B |
| 80 | `HELPTEXTBASE` | 16 | 5 B | 86 B |
| 81 | `MAXLEVELBASE` | 48 | 4 B | 198 B |
| 82 | `INSTALLBASE` | 12 | 7 B | 90 B |
| 83 | `DARKDEVILBASE` | 56 | 9 B | 510 B |
| 84 | `CASHITEMGROUPBASE` | 7 | 3 B | 27 B |
| 85 | `ITEMPACKBASE` | 16 | 5 B | 86 B |
| 86 | `PORTALINFOBASE` | 6 | 5 B | 36 B |
| 87 | `ITEMDESCBASE` | 274 | 4 B | 1102 B |

## 2. Skema Tabel Inti yang Sudah Terverifikasi

### Table 0: `CHARCLASSBASE` (6 × 17 B)
| ID | Nama | Deskripsi (Awal) | Raw Bytes `[4..16]` (Stats/Growth — per-field *TBD*) |
|---:|---|---|---|
| 0 | Barbarian | Barbarians are tenacious warriors that suddenly explode with... | `1e141e0a0a0a000a50000e8601` |
| 1 | Templar | Templars use their holy power to protect, heal, and reinforc... | `140a1e14140a0a0a39001e8701` |
| 2 | Rogue | Rogues are infiltration and poison specialists that inflict ... | `1e1e140a0a0a140a24002e8801` |
| 3 | Shadow Hunter | Shadow Hunters are snipers whose powerful, long-ranged attac... | `141e140a140a1e0aad003e8901` |
| 4 | Priest | Priests use holy power to protect and strengthen their party... | `0a0a141e1e0a280aa5004e8a01` |
| 5 | Arch Mage | Arch Mages wield the power of Fire, Ice, and Lightning to ca... | `0a0a141e1e0a320aa5005e8b01` |

### Table 52: `MAPCOLORBASE` (8 × 16 B = 8 × `uint16_le`)
Setiap baris menyimpan 6 ID chunk palet RGB565 pada `i_tile.dat` (untuk grup tile 0..5) + 2 ID chunk palet pada `i_mapfeature.dat`:
- **Set 0:** tiles=`[1465, 1470, 1473, 1478, 1480, 1483]`, mapfeatures=`[118, 123]`
- **Set 1:** tiles=`[1466, 1470, 1474, 1478, 1481, 1483]`, mapfeatures=`[119, 123]`
- **Set 2:** tiles=`[1468, 1470, 1475, 1478, 1481, 1483]`, mapfeatures=`[120, 123]`
- **Set 3:** tiles=`[1467, 1470, 1476, 1478, 1482, 1484]`, mapfeatures=`[121, 123]`
- **Set 4:** tiles=`[1469, 1470, 1477, 1478, 1480, 1483]`, mapfeatures=`[122, 123]`
- **Set 5:** tiles=`[1465, 1470, 1473, 1478, 1480, 1483]`, mapfeatures=`[118, 123]`
- **Set 6:** tiles=`[1465, 1471, 1473, 1479, 1480, 1483]`, mapfeatures=`[121, 124]`
- **Set 7:** tiles=`[1465, 1472, 1473, 1479, 1480, 1483]`, mapfeatures=`[118, 124]`

### Table 53: `MAPINFOBASE` (221 × 10 B)
```c
struct MapInfoRow {
    uint16_t nameId;        // Index ke memorytext_en.dat
    uint8_t  flags;         // Map flags / properties (TBD bitmask)
    uint8_t  colorSetId;    // Index ke MAPCOLORBASE (0..7)
    uint8_t  worldNodeId;   // World map node / region link (255 = none)
    uint8_t  field5;        // Level / encounter group (TBD)
    int16_t  ambientSfxId;  // Index ke SOUNDEFFECTBASE (-1 = none)
    uint8_t  bgmId;         // Index ke SOUNDBGMBASE (255 = none)
    uint8_t  regionOrArea;  // Area / sub-zone ID (TBD)
};
```

Contoh 12 map pertama:
| Map ID | Nama | `colorSetId` | BGM | Ambient SFX |
|---:|---|---:|---|---|
| 0 | Giant Forest | 1 | BGM3 (`3`) | Ambience_Dark_Forest (`165`) |
| 1 | Sacred Tree Ground | 1 | BGM3 (`3`) | Ambience_Dark_Forest (`165`) |
| 2 | Carnia | 1 | BGM1 (`1`) | Ambience_Plain (`163`) |
| 3 | West Carnian Forest | 1 | BGM1 (`1`) | Ambience_Plain (`163`) |
| 4 | Carnia | 1 | BGM3 (`3`) | Ambience_Dark_Forest (`165`) |
| 5 | Islet | 0 | BGM1 (`1`) | - (`-1`) |
| 6 | Network Domain | 0 | BGM2 (`2`) | - (`-1`) |
| 7 | Carnian Inn | 0 | BGM1 (`1`) | - (`-1`) |
| 8 | Carnian Grocery Shop | 0 | BGM1 (`1`) | - (`-1`) |
| 9 | Carnian Chief's house | 0 | BGM1 (`1`) | - (`-1`) |
| 10 | Ruined Village | 2 | BGM10 (`11`) | Ambience_Death_Forest (`166`) |
| 11 | Frost Wind Cave | 0 | - (`255`) | Ambience_Cave (`160`) |

### Table 77: `SOUNDBGMBASE` (13 × 2 B -> `memorytext_e.dat`)
- **0:** `Title` (`Title.ogg.jpg` verified)
- **1:** `BGM1` (`BGM1.ogg.jpg` verified)
- **2:** `BGM2` (`BGM2.ogg.jpg` verified)
- **3:** `BGM3` (`BGM3.ogg.jpg` verified)
- **4:** `BGM4` (`BGM4.ogg.jpg` verified)
- **5:** `BGM5` (`BGM5.ogg.jpg` verified)
- **6:** `BGM6` (`BGM6.ogg.jpg` verified)
- **7:** `BGM9` (`BGM9.ogg.jpg` verified)
- **8:** `OST1` (`OST1.ogg.jpg` verified)
- **9:** `OST2` (`OST2.ogg.jpg` verified)
- **10:** `OST3` (`OST3.ogg.jpg` verified)
- **11:** `BGM10` (`BGM10.ogg.jpg` verified)
- **12:** `(empty)` 

### Tabel Lain yang Teridentifikasi
- **Table 12 `ITEMDATABASE`** (1.091 × 17 B): `[0..1] uint16 nameId` ke `memorytext_en.dat` (contoh: `Money`, `Handbag`, `Small Bag`; field sisanya *TBD*).
- **Table 44 `MONDATABASE`** (493 × 37 B): `[0..1] uint16 nameId` ke `memorytext_en.dat` (contoh: `Reindeer`, `Skeleton`, `Epere`; stats/AI/drop *TBD*).
- **Table 47 `NPCINFOBASE`** (536 × 9 B): `[0..1] uint16 nameId` ke `memorytext_en.dat` (contoh: `Carnian Innkeeper`, `Young Blood Tornado`).
- **Table 62 `QUESTINFOBASE`** (312 × 32 B): `[2..3] uint16 nameId` ke `memorytext_en.dat` (contoh: `The Village under Attack`, `Reindeer Leather Delivery`).
- **Table 76 `SOUNDEFFECTBASE`** (169 × 2 B): `uint16 engineStrId` ke `memorytext_e.dat` (168/169 terverifikasi ada di `game_res/*.ogg.jpg`).
