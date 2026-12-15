import fs from 'node:fs';
import path from 'node:path';

const ROOT = 'd:/Inotia 3';
const SO_PATH = path.join(ROOT, 'apktool/lib/armeabi/libgame.so');
const UNPACK_DAT = path.join(ROOT, 're_rgds/unpacked/dat');
const RES_DIR = path.join(ROOT, 'apktool/assets/common/game_res');
const DOCS_DIR = path.join(ROOT, 're_rgds/docs');

function loadMemoryText(filePath) {
  const b = fs.readFileSync(filePath);
  const count = b.readUInt32LE(0);
  const out = [];
  for (let i = 0; i < count; i++) {
    const o = 4 + i * 3;
    const s = b[o] | (b[o + 1] << 8) | (b[o + 2] << 16);
    const e = i + 1 < count ? b[o + 3] | (b[o + 4] << 8) | (b[o + 5] << 16) : b.length;
    out.push(b.subarray(s, e).toString('utf8').replace(/\0+$/, ''));
  }
  return out;
}

function loadGameDat(filePath) {
  const b = fs.readFileSync(filePath);
  const count = b.readUInt32LE(0);
  const base = 5 + count * 3;
  const tables = [];
  let prev = 0;
  for (let i = 0; i < count; i++) {
    const o = 5 + i * 3;
    const end = b[o] | (b[o + 1] << 8) | (b[o + 2] << 16);
    const chunk = b.subarray(base + prev, base + end);
    tables.push({
      index: i,
      rows: chunk.readUInt32LE(0),
      rowSize: chunk.readUInt16LE(4),
      bytes: chunk.length,
      data: chunk.subarray(6),
    });
    prev = end;
  }
  return tables;
}

function read88TableNamesFromElf(soPath) {
  const buf = fs.readFileSync(soPath);
  const e_shoff = buf.readUInt32LE(32);
  const e_shentsize = buf.readUInt16LE(46);
  const e_shnum = buf.readUInt16LE(48);
  const e_shstrndx = buf.readUInt16LE(50);
  const shstrOff = buf.readUInt32LE(e_shoff + e_shstrndx * e_shentsize + 16);
  const readZ = (off) => {
    let e = off;
    while (buf[e] !== 0) e++;
    return buf.subarray(off, e).toString('ascii');
  };

  let dynsym = null, dynstr = null;
  for (let i = 0; i < e_shnum; i++) {
    const o = e_shoff + i * e_shentsize;
    const name = readZ(shstrOff + buf.readUInt32LE(o));
    const sec = { offset: buf.readUInt32LE(o + 16), size: buf.readUInt32LE(o + 20), entsize: buf.readUInt32LE(o + 36) };
    if (name === '.dynsym') dynsym = sec;
    if (name === '.dynstr') dynstr = sec;
  }

  const pdatas = [];
  const count = dynsym.size / dynsym.entsize;
  for (let i = 1; i < count; i++) {
    const o = dynsym.offset + i * dynsym.entsize;
    const st_name = buf.readUInt32LE(o);
    const st_value = buf.readUInt32LE(o + 4);
    const st_shndx = buf.readUInt16LE(o + 14);
    if (st_shndx === 0) continue;
    const name = readZ(dynstr.offset + st_name);
    // The 88 game.dat table pointers sit contiguously at 0x14d790 .. 0x14da48 (step 8 bytes)
    if (name.endsWith('_pData') && st_value >= 0x14d790 && st_value <= 0x14da48) {
      pdatas.push({ name: name.replace(/_pData$/, ''), addr: st_value });
    }
  }
  pdatas.sort((a, b) => b.addr - a.addr);
  return pdatas;
}

const elfTables = read88TableNamesFromElf(SO_PATH);
const tables = loadGameDat(path.join(UNPACK_DAT, 'game.dat'));
const textEn = loadMemoryText(path.join(UNPACK_DAT, 'memorytext_en.dat'));
const textEng = loadMemoryText(path.join(UNPACK_DAT, 'memorytext_e.dat'));

if (elfTables.length !== tables.length) {
  throw new Error(`Table count mismatch: ELF=${elfTables.length} vs game.dat=${tables.length}`);
}

const tableCatalog = tables.map((t, idx) => ({
  index: idx,
  name: elfTables[idx].name,
  elfAddr: `0x${elfTables[idx].addr.toString(16)}`,
  rows: t.rows,
  rowSize: t.rowSize,
  bytes: t.bytes,
}));

// Decode Table 0: CHARCLASSBASE (6 x 17B)
const charClasses = [];
{
  const t = tables[0];
  for (let r = 0; r < t.rows; r++) {
    const row = t.data.subarray(r * t.rowSize, (r + 1) * t.rowSize);
    const nameId = row.readUInt16LE(0);
    const descId = row.readUInt16LE(2);
    charClasses.push({
      id: r,
      nameId,
      name: textEn[nameId] ?? '',
      descId,
      desc: textEn[descId] ?? '',
      rawStatsHex: row.subarray(4).toString('hex'),
      rawBytes: [...row.subarray(4)],
    });
  }
}

// Decode Table 52: MAPCOLORBASE (8 x 16B = 8 x uint16)
const mapColorSets = [];
{
  const t = tables[52];
  for (let r = 0; r < t.rows; r++) {
    const row = t.data.subarray(r * t.rowSize, (r + 1) * t.rowSize);
    const pals = [];
    for (let k = 0; k < 8; k++) pals.push(row.readUInt16LE(k * 2));
    mapColorSets.push({
      id: r,
      tilePalettes: pals.slice(0, 6),
      featurePalettes: pals.slice(6, 8),
    });
  }
}

// Decode Table 76 & 77: SOUNDEFFECTBASE & SOUNDBGMBASE
const bgmList = [];
{
  const t = tables[77];
  for (let r = 0; r < t.rows; r++) {
    const strId = t.data.readUInt16LE(r * t.rowSize);
    const name = textEng[strId] ?? '';
    const oggExists = name.length > 0 && fs.existsSync(path.join(RES_DIR, `${name}.ogg.jpg`));
    bgmList.push({ id: r, engineStrId: strId, name, oggExists });
  }
}

const sfxList = [];
{
  const t = tables[76];
  for (let r = 0; r < t.rows; r++) {
    const strId = t.data.readUInt16LE(r * t.rowSize);
    const name = textEng[strId] ?? '';
    const oggExists = name.length > 0 && fs.existsSync(path.join(RES_DIR, `${name}.ogg.jpg`));
    sfxList.push({ id: r, engineStrId: strId, name, oggExists });
  }
}

// Decode Table 53: MAPINFOBASE (221 x 10B)
const mapInfos = [];
{
  const t = tables[53];
  for (let r = 0; r < t.rows; r++) {
    const row = t.data.subarray(r * t.rowSize, (r + 1) * t.rowSize);
    const nameId = row.readUInt16LE(0);
    const flags = row[2];
    const colorSetId = row[3];
    const worldNodeId = row[4];
    const field5 = row[5];
    const ambientSfxId = row.readInt16LE(6);
    const bgmId = row[8];
    const regionOrAreaId = row[9];
    mapInfos.push({
      mapId: r,
      nameId,
      name: textEn[nameId] ?? '',
      flags,
      colorSetId,
      worldNodeId,
      field5,
      ambientSfxId,
      ambientName: ambientSfxId >= 0 && ambientSfxId < sfxList.length ? sfxList[ambientSfxId].name : null,
      bgmId,
      bgmName: bgmId < bgmList.length ? bgmList[bgmId].name : null,
      regionOrAreaId,
    });
  }
}

// Sample items (Table 12), monsters (Table 44), NPCs (Table 47), quests (Table 62)
const sampleItems = [];
for (let r = 0; r < Math.min(10, tables[12].rows); r++) {
  const row = tables[12].data.subarray(r * tables[12].rowSize, (r + 1) * tables[12].rowSize);
  const nameId = row.readUInt16LE(0);
  sampleItems.push({ id: r, nameId, name: textEn[nameId] ?? '', hex: row.toString('hex') });
}
const sampleMonsters = [];
for (let r = 0; r < Math.min(10, tables[44].rows); r++) {
  const row = tables[44].data.subarray(r * tables[44].rowSize, (r + 1) * tables[44].rowSize);
  const nameId = row.readUInt16LE(0);
  sampleMonsters.push({ id: r, nameId, name: textEn[nameId] ?? '', hex: row.slice(0, 16).toString('hex') });
}
const sampleQuests = [];
for (let r = 0; r < Math.min(10, tables[62].rows); r++) {
  const row = tables[62].data.subarray(r * tables[62].rowSize, (r + 1) * tables[62].rowSize);
  const nameId = row.readUInt16LE(2);
  sampleQuests.push({ id: r, nameId, name: textEn[nameId] ?? '', hex: row.slice(0, 16).toString('hex') });
}

const schema = {
  tableCount: tableCatalog.length,
  tables: tableCatalog,
  charClasses,
  mapColorSets,
  bgmList,
  sfxSummary: {
    total: sfxList.length,
    existingOggs: sfxList.filter((s) => s.oggExists).length,
  },
  mapInfos,
  samples: {
    items: sampleItems,
    monsters: sampleMonsters,
    quests: sampleQuests,
  },
};

fs.writeFileSync(path.join(DOCS_DIR, 'gamedata_schema.json'), JSON.stringify(schema, null, 2));

const doc = `# Inotia 3 (\`v1.4.5\`) \`game.dat\` 88-Table Schema

Dipetakan langsung dari symbol global \`*_pData\` (\`0x14da48\` .. \`0x14d790\`) di \`libgame.so\` ke 88 tabel fixed-row pada \`game.dat\`.

## 1. Daftar Lengkap 88 Tabel \`game.dat\`

| Idx | Nama Tabel C (\`*_pData\`) | Rows | Row Size | Total Bytes |
|---:|---|---:|---:|---:|
${tableCatalog.map((t) => `| ${t.index} | \`${t.name}\` | ${t.rows} | ${t.rowSize} B | ${t.bytes} B |`).join('\n')}

## 2. Skema Tabel Inti yang Sudah Terverifikasi

### Table 0: \`CHARCLASSBASE\` (6 × 17 B)
| ID | Nama | Deskripsi (Awal) | Raw Bytes \`[4..16]\` (Stats/Growth — per-field *TBD*) |
|---:|---|---|---|
${charClasses.map((c) => `| ${c.id} | ${c.name} | ${c.desc.slice(0, 60)}... | \`${c.rawStatsHex}\` |`).join('\n')}

### Table 52: \`MAPCOLORBASE\` (8 × 16 B = 8 × \`uint16_le\`)
Setiap baris menyimpan 6 ID chunk palet RGB565 pada \`i_tile.dat\` (untuk grup tile 0..5) + 2 ID chunk palet pada \`i_mapfeature.dat\`:
${mapColorSets.map((m) => `- **Set ${m.id}:** tiles=\`[${m.tilePalettes.join(', ')}]\`, mapfeatures=\`[${m.featurePalettes.join(', ')}]\``).join('\n')}

### Table 53: \`MAPINFOBASE\` (221 × 10 B)
\`\`\`c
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
\`\`\`

Contoh 12 map pertama:
| Map ID | Nama | \`colorSetId\` | BGM | Ambient SFX |
|---:|---|---:|---|---|
${mapInfos.slice(0, 12).map((m) => `| ${m.mapId} | ${m.name} | ${m.colorSetId} | ${m.bgmName || '-'} (\`${m.bgmId}\`) | ${m.ambientName || '-'} (\`${m.ambientSfxId}\`) |`).join('\n')}

### Table 77: \`SOUNDBGMBASE\` (13 × 2 B -> \`memorytext_e.dat\`)
${bgmList.map((b) => `- **${b.id}:** \`${b.name || '(empty)'}\` ${b.oggExists ? '(`' + b.name + '.ogg.jpg` verified)' : ''}`).join('\n')}

### Tabel Lain yang Teridentifikasi
- **Table 12 \`ITEMDATABASE\`** (1.091 × 17 B): \`[0..1] uint16 nameId\` ke \`memorytext_en.dat\` (contoh: \`Money\`, \`Handbag\`, \`Small Bag\`; field sisanya *TBD*).
- **Table 44 \`MONDATABASE\`** (493 × 37 B): \`[0..1] uint16 nameId\` ke \`memorytext_en.dat\` (contoh: \`Reindeer\`, \`Skeleton\`, \`Epere\`; stats/AI/drop *TBD*).
- **Table 47 \`NPCINFOBASE\`** (536 × 9 B): \`[0..1] uint16 nameId\` ke \`memorytext_en.dat\` (contoh: \`Carnian Innkeeper\`, \`Young Blood Tornado\`).
- **Table 62 \`QUESTINFOBASE\`** (312 × 32 B): \`[2..3] uint16 nameId\` ke \`memorytext_en.dat\` (contoh: \`The Village under Attack\`, \`Reindeer Leather Delivery\`).
- **Table 76 \`SOUNDEFFECTBASE\`** (169 × 2 B): \`uint16 engineStrId\` ke \`memorytext_e.dat\` (${schema.sfxSummary.existingOggs}/${schema.sfxSummary.total} terverifikasi ada di \`game_res/*.ogg.jpg\`).
`;

fs.writeFileSync(path.join(DOCS_DIR, 'GAMEDATA_SCHEMA.md'), doc);
console.log('Extracted 88 tables. BGM verified:', bgmList.filter((b) => b.oggExists).length, '/ 12 non-empty; SFX verified:', schema.sfxSummary.existingOggs, '/', schema.sfxSummary.total);
