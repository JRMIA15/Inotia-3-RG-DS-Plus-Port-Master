import fs from 'node:fs';
import path from 'node:path';
import { decodeLzma1Raw } from './unpack_assets.mjs';

const ROOT = 'd:/Inotia 3';
const UNPACK = path.join(ROOT, 're_rgds/unpacked');
const DOCS = path.join(ROOT, 're_rgds/docs');

// 1. Parse all 11 .pngi files against .png IHDR
const pngiResults = [];
for (const f of fs.readdirSync(path.join(UNPACK, 'pngi')).sort()) {
  const b = fs.readFileSync(path.join(UNPACK, 'pngi', f));
  const count = b.readUInt32LE(0);
  const recSize = b.readUInt16LE(4);
  const pngPath = path.join(UNPACK, 'png', f.replace(/\.pngi$/, '.png'));
  const pb = fs.readFileSync(pngPath);
  const pngW = pb.readUInt32BE(16);
  const pngH = pb.readUInt32BE(20);

  let oob = 0;
  const rects = [];
  for (let i = 0; i < count; i++) {
    const o = 6 + i * recSize;
    const x = b.readUInt16LE(o);
    const y = b.readUInt16LE(o + 2);
    const w = b.readUInt16LE(o + 4);
    const h = b.readUInt16LE(o + 6);
    const ox = b.readInt16LE(o + 8);
    const oy = b.readInt16LE(o + 10);
    if (x + w > pngW || y + h > pngH) oob++;
    rects.push({ x, y, w, h, ox, oy });
  }
  pngiResults.push({
    file: f,
    count,
    recSize,
    exactSize: 6 + count * recSize === b.length,
    pngSize: `${pngW}x${pngH}`,
    oob,
    sample: rects[0],
  });
}

// 2. Parse all 214 m*.dat map files
const mapFiles = fs
  .readdirSync(path.join(UNPACK, 'dat'))
  .filter((f) => /^m\d+\.dat$/.test(f))
  .sort((a, b) => parseInt(a.slice(1), 10) - parseInt(b.slice(1), 10));

let mapsExact = 0;
let minW = 999, maxW = 0, minH = 999, maxH = 0;
let totalPortals = 0, totalFeatures = 0;
const sampleMaps = [];

for (const f of mapFiles) {
  const b = fs.readFileSync(path.join(UNPACK, 'dat', f));
  const flags = b.readUInt16LE(0);
  const w = b[2];
  const h = b[3];
  minW = Math.min(minW, w);
  maxW = Math.max(maxW, w);
  minH = Math.min(minH, h);
  maxH = Math.max(maxH, h);

  let p = 4 + w * h * 2;
  const meta = [];
  for (let i = 0; i < 5; i++) meta.push(b.readUInt16LE(p + i * 2));
  const totalLayers = b.readUInt16LE(p + 10);
  const featCount = b.readUInt16LE(p + 12);
  totalFeatures += featCount;
  p += 14 + featCount * 4;

  const subLayers = [];
  for (let l = 1; l < totalLayers; l++) {
    const tag = b[p];
    const cnt = b.readUInt16LE(p + 1);
    subLayers.push({ layer: l, tag: `0x${tag.toString(16)}`, count: cnt });
    p += 3 + cnt * 4;
  }
  const portalCount = b[p];
  totalPortals += portalCount;
  const end = p + 1 + portalCount * 6;
  const exact = end === b.length;
  if (exact) mapsExact++;

  if (['m0.dat', 'm1.dat', 'm2.dat', 'm5.dat', 'm29.dat', 'm100.dat'].includes(f)) {
    sampleMaps.push({ file: f, flags, width: w, height: h, totalLayers, featCount, portalCount, exact });
  }
}

// 3. Parse map.dat container
const mapPack = fs.readFileSync(path.join(UNPACK, 'dat/map.dat'));
const mapPackCount = mapPack.readUInt32LE(0);
const mapPackBase = 5 + mapPackCount * 3;
let mPrev = 0;
for (let i = 0; i < mapPackCount; i++) {
  const o = 5 + i * 3;
  mPrev = mapPack[o] | (mapPack[o + 1] << 8) | (mapPack[o + 2] << 16);
}
const mapPackExact = mapPackBase + mPrev === mapPack.length;

// 4. Parse memorytext*.dat
const memoryTextResults = [];
for (const f of fs.readdirSync(path.join(UNPACK, 'dat')).filter((x) => x.startsWith('memorytext')).sort()) {
  const b = fs.readFileSync(path.join(UNPACK, 'dat', f));
  const count = b.readUInt32LE(0);
  const tableEnd = 4 + count * 3;
  const firstOff = b[4] | (b[5] << 8) | (b[6] << 16);
  const secondOff = b[7] | (b[8] << 8) | (b[9] << 16);
  const firstStr = b.subarray(firstOff, secondOff).toString('utf8').replace(/\0+$/, '');
  memoryTextResults.push({
    file: f,
    count,
    firstOffsetMatchesHeaderEnd: firstOff === tableEnd,
    sample0: firstStr,
  });
}

// 5. Parse game.dat (88 fixed-row tables)
const gd = fs.readFileSync(path.join(UNPACK, 'dat/game.dat'));
const gdCount = gd.readUInt32LE(0);
const gdBase = 5 + gdCount * 3;
let gdPrev = 0;
let gdFixedOk = 0;
const gdTables = [];
for (let i = 0; i < gdCount; i++) {
  const o = 5 + i * 3;
  const end = gd[o] | (gd[o + 1] << 8) | (gd[o + 2] << 16);
  const chunk = gd.subarray(gdBase + gdPrev, gdBase + end);
  const rows = chunk.readUInt32LE(0);
  const rowSize = chunk.readUInt16LE(4);
  if (6 + rows * rowSize === chunk.length) gdFixedOk++;
  gdTables.push({ table: i, rows, rowSize, bytes: chunk.length });
  gdPrev = end;
}

// 6. Parse all 13 i_*.dat sprite/tile/animation packs
const spritePacks = [];
for (const f of fs.readdirSync(path.join(UNPACK, 'dat')).filter((x) => x.startsWith('i_')).sort()) {
  const b = fs.readFileSync(path.join(UNPACK, 'dat', f));
  const totalCount = b.readUInt32LE(0);
  const counts = [];
  for (let i = 0; i < 6; i++) counts.push(b.readUInt16LE(4 + i * 2));
  const sumCounts = counts.reduce((a, c) => a + c, 0);
  const lastOffIdx = 16 + totalCount * 3;
  const endOffset = (b[lastOffIdx] | (b[lastOffIdx + 1] << 8) | (b[lastOffIdx + 2] << 16)) & 0x7fffff;

  // Verify decoding first 10 chunks
  let lzmaEntries = 0, rawEntries = 0, decodeOk = 0;
  for (let i = 0; i < totalCount; i++) {
    const o0 = 16 + i * 3;
    const o1 = 16 + (i + 1) * 3;
    const v0 = b[o0] | (b[o0 + 1] << 8) | (b[o0 + 2] << 16);
    const v1 = b[o1] | (b[o1 + 1] << 8) | (b[o1 + 2] << 16);
    const isLzma = (v0 & 0x800000) !== 0;
    if (isLzma) lzmaEntries++;
    else rawEntries++;
    if (i < 16) {
      const raw = b.subarray(v0 & 0x7fffff, v1 & 0x7fffff);
      if (!isLzma) decodeOk++;
      else {
        const dec = decodeLzma1Raw(raw, 14, raw.subarray(1, 6), raw.readUInt32LE(6));
        if (dec.length === raw.readUInt32LE(6)) decodeOk++;
      }
    }
  }

  spritePacks.push({
    file: f,
    totalCount,
    counts,
    countsSumMatchesTotal: sumCounts === totalCount,
    endOffsetMatchesFileSize: endOffset === b.length,
    lzmaEntries,
    rawEntries,
    sampleDecodedOk: decodeOk,
  });
}

// 7. font.fnt
const fnt = fs.readFileSync(path.join(UNPACK, 'font.fnt'));
const fntInfo = {
  file: 'font.fnt',
  bytes: fnt.length,
  glyphBytes: 12,
  glyphCount: fnt.length / 12,
  dimensions: '8x12 1bpp (0=ink, 1=bg)',
};

const summary = {
  pngi: pngiResults,
  maps: {
    totalFiles: mapFiles.length,
    exactParsed: mapsExact,
    widthRange: [minW, maxW],
    heightRange: [minH, maxH],
    totalPortals,
    totalFeatures,
    samples: sampleMaps,
  },
  mapPack: { file: 'map.dat', count: mapPackCount, exactEnd: mapPackExact },
  memoryText: memoryTextResults,
  gameDat: {
    file: 'game.dat',
    tableCount: gdCount,
    fixedTablesExact: gdFixedOk,
    exactEnd: gdBase + gdPrev === gd.length,
    first10Tables: gdTables.slice(0, 10),
  },
  spritePacks,
  font: fntInfo,
};

fs.writeFileSync(path.join(DOCS, 'formats_summary.json'), JSON.stringify(summary, null, 2));

console.log('PNGI exact/oob:', pngiResults.filter((r) => r.exactSize && r.oob === 0).length, '/', pngiResults.length);
console.log('Maps exact:', mapsExact, '/', mapFiles.length, `W=[${minW}..${maxW}] H=[${minH}..${maxH}]`);
console.log('map.dat:', mapPackCount, 'entries, exact:', mapPackExact);
console.log('game.dat:', gdFixedOk, '/', gdCount, 'tables exact');
console.log('i_*.dat packs:', spritePacks.filter((p) => p.countsSumMatchesTotal && p.endOffsetMatchesFileSize).length, '/', spritePacks.length, 'exact');
console.log('font.fnt:', fntInfo.glyphCount, 'glyphs (8x12)');
