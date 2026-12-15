# Inotia 3 (`v1.4.5`) Reverse-Engineered Asset Formats

All 464 files in `apktool/assets/common/game_res/` were analyzed and verified with `re_rgds/tools/unpack_assets.mjs` and `re_rgds/tools/inspect_formats.mjs`.

---

## 1. Container & Compression (`*.dat.jpg`, `*.pngi.jpg`)

Every compressed asset uses a custom Com2uS LZMA1 wrapper (decoded in `libgame.so` via `LZMA_GetDecodeSize` / `LZMA_DecodeEx` / `LZMA_Compression_Decode`).

### Variant A: Standard File Wrapper (244 files)
```c
struct Com2usLzmaFileHeader {
    uint8_t  compressedFlag;      // 0x01 = LZMA1 compressed
    uint8_t  reserved;            // 0x00
    uint8_t  lzmaProps[5];        // Standard LZMA1 props (typically 5d 00 00 00 01 -> lc=3, lp=0, pb=2, dict=16MB)
    uint32_t uncompressedSize;    // Little-endian (offset 7..10)
    uint32_t packerGarbage;       // Offset 11..14: uninitialized memory on maps/tiles — MUST IGNORE
    uint8_t  bitstream[];         // Offset 15..EOF: raw LZMA1 stream
};
```

### Variant B: Prefixed 8-byte Wrapper (`map.dat.jpg` only)
- Offset `0..7`: `uint32_t outerSize` + `uint32_t 0`
- Offset `8..EOF`: Standard Variant A header + LZMA1 bitstream (`986,306` bytes decoded).

### Variant C: Uncompressed (`portrait7.pngi.jpg`, `i_imgfont.dat.jpg`)
- `portrait7.pngi.jpg`: `compressedFlag == 0x00`, payload starts at byte `1`.
- `i_imgfont.dat.jpg`: raw unwrapped `i_imgfont.dat` directly at byte `0`.

### Variant D: Raw Media (`*.png.jpg`, `*.ogg.jpg`, `font.fnt.jpg`)
- **36 `.png.jpg`**: Standard PNG (`89 50 4E 47 ...`), renamed `.jpg` to bypass AAPT compression.
- **180 `.ogg.jpg`**: Standard Ogg Vorbis (`OggS`), 10.13 MB total.
- **`font.fnt.jpg`**: Raw 3,960-byte bitmap font.

---

## 2. Sprite Atlas Index (`*.pngi`) — Verified 11 / 11

All 11 `.pngi` files describe sub-rectangles inside their matching 512×512 `.png` with 0 out-of-bounds rectangles:

```c
struct PngiHeader {
    uint32_t count;      // Number of sub-rectangles
    uint16_t recordSize; // Always 12
};

struct PngiRecord {
    uint16_t x;          // Atlas X (px)
    uint16_t y;          // Atlas Y (px)
    uint16_t w;          // Width (px)
    uint16_t h;          // Height (px)
    int16_t  anchorX;    // Signed draw offset X
    int16_t  anchorY;    // Signed draw offset Y
};
```

---

## 3. Map Files (`m*.dat` & `map.dat`) — Verified 214 / 214 Maps + 221-Map Pack

### `map.dat` Pack Container
- `uint32_t count` (`221`), `uint8_t pad` (`0x00`), followed by `221 × uint24_le endOffsets` relative to `base = 5 + count * 3` (`668`).
- Each chunk begins with a 1-byte `0x00` prefix followed by the `m*.dat` payload.

### `m*.dat` Structure (Exact Byte-for-Byte Match on All 214 Files)
Map dimensions across all 214 maps range `width = [17..70]`, `height = [20..64]` tiles (16×16 px per tile).

```c
struct MapHeader {
    uint16_t flags;                  // Typically 0x0000
    uint8_t  width;                  // Grid width (tiles)
    uint8_t  height;                 // Grid height (tiles)
    uint16_t baseLayer[height][width]; // Tile ID + collision/blocking flags (e.g. 0x8000 bit)
};

// Followed immediately at offset (4 + width * height * 2):
struct MapTailHeader {
    uint16_t meta[5];        // TBD exact per-field meaning (tile counts / layer metadata)
    uint16_t totalLayers;    // Total layers including baseLayer (6..10) -> (totalLayers - 1) tagged blocks follow
    uint16_t featureCount;   // Map feature placements (4 bytes each)
};

struct MapFeature {          // featureCount entries
    uint8_t x;
    uint8_t y;
    uint8_t layerOrFlags;    // TBD exact bitmask
    uint8_t featureId;
};

// Followed by (totalLayers - 1) tagged sparse tile blocks (layer = 1 .. totalLayers - 1):
struct MapSparseLayer {
    uint8_t  tag;            // (tag & 0x0F) == layer index (1..9); high nibble = layer flags/type
    uint16_t count;          // Number of 4-byte records
    struct {
        uint8_t x;
        uint8_t y;
        uint8_t attr;        // Tile flags / sub-palette / flip
        uint8_t tileId;      // Tile index
    } tiles[count];
};

// Followed at the very end of the file by portals/links:
struct MapPortals {
    uint8_t portalCount;     // Total 1,087 portals across 214 maps
    struct {
        uint8_t x;
        uint8_t y;
        uint8_t destMapId;
        uint8_t destX;
        uint8_t destY;
        uint8_t flagsOrDir;
    } portals[portalCount];
};
```

---

## 4. Database Tables (`game.dat`) — Verified 88 / 88 Tables

```c
struct GameDatHeader {
    uint32_t tableCount;        // 88 tables
    uint8_t  pad;               // 0x00
    // 88 × uint24_le endOffsets relative to base = 5 + 88 * 3 (269)
};

struct FixedTable {
    uint32_t rowCount;
    uint16_t rowSize;           // Verified: 6 + rowCount * rowSize == tableByteLength for all 88/88 tables
    uint8_t  rows[rowCount][rowSize];
};
```
- **Table 0** (`6 rows × 17 bytes`): Playable classes (`Barbarian`, `Templar`, `Rogue`, `Shadow Hunter`, `Arch Mage`, `Priest`) referencing `memorytext_en.dat` indices `(0,1), (2,3), (4,5), (6,7), (8,9), (10,11)` and base stats.
- **Table 1..87**: Skill trees, items, monsters, drop tables, quests, shop/mix recipes (exact per-column schemas `TBD` via `EXCELDATA_Create` disassembly).

---

## 5. Localization String Tables (`memorytext*.dat`) — Verified 7 / 7

- `memorytext_en.dat`: `18,251` UTF-8 strings; Korean/FR/JP/ZH-Hans/ZH-Hant have `18,250` strings; `memorytext_e.dat` has `1,598` strings.
```c
struct MemoryTextHeader {
    uint32_t count;
    // count × uint24_le byte offsets from file start (first offset == 4 + count * 3)
    // Followed by null-terminated UTF-8 string pool
};
```

---

## 6. Sprite, Tile & Animation Packs (`i_*.dat`) — Verified 13 / 13

Covers `i_character.dat`, `i_effect.dat`, `i_imgfont.dat`, `i_item.dat`, `i_mapfeature.dat`, `i_monster0..4.dat`, `i_npc.dat`, `i_tile.dat`, `i_ui.dat`.

```c
struct SpritePackHeader {
    uint32_t totalCount;
    uint16_t counts[6];     // Sum of counts[0..5] == totalCount on all 13/13 files
                            // [0]=bitmaps, [1]=composite/sub, [2]=frames, [3]=animations, [4..5]=extra/palettes
    // Followed at offset 16 by (totalCount + 1) × uint24_le entries:
    //   uint32_t offset = entry & 0x7FFFFF;
    //   bool isLzma     = (entry & 0x800000) != 0; // If true, chunk uses raw LZMA_Compression_Decode header:
    //                                              // [0]=0x00, [1..5]=props, [6..9]=u32 size, [10..13]=pad, [14..]=stream
};
```

### Decoded Chunk Sub-Formats
- **Bitmap Sprite (`0x81` = 4bpp paletted, `0x83`/`0x03` = 8bpp indexed, `0x01` = 2bpp/4bpp):**
  - Byte `0`: format (`0x81`, `0x83`, `0x03`, `0x01`)
  - Byte `1`: `uint8_t width`
  - Byte `2`: `uint8_t height`
  - Bytes `3..4`: `int16_t anchorX`
  - Bytes `5..6`: `int16_t anchorY`
  - Byte `7`: For `0x81`, `paletteCountMinus1` (`numColors = byte[7] + 1`, followed by `numColors × uint16_t RGB565` where `0x2484` is the transparent color key, then `ceil((w*h)/2)` packed nibble pixels!). For `0x03`/`0x83`, `w * h` 8-bit palette indices using a shared pack palette (e.g., `i_tile.dat` chunk `1484`).
- **Composite Frame:** `[uint8_t partCount][partCount × 10 bytes]` (`spriteIdx, x, y, flags/flip` — exact byte fields `TBD`).
- **Animation Sequence:** `[uint8_t frameCount][frameCount × 7 bytes]` (`frameIdx, duration, flags` — exact byte fields `TBD`).

---

## 7. Bitmap Font (`font.fnt`)
- Fixed `3,960` bytes = **`330` glyphs × `12` bytes**.
- Each glyph is **`8 × 12` pixels, 1 bpp** (`0` bit = ink, `1` bit = transparent background), containing Hangul Jamo + glyph blocks.
