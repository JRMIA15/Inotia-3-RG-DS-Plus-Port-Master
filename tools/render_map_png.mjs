import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { decodeLzma1Raw } from './unpack_assets.mjs';

const ROOT = 'd:/Inotia 3';
const UNPACK_DAT = path.join(ROOT, 're_rgds/unpacked/dat');
const DOCS_DIR = path.join(ROOT, 're_rgds/docs');
const PREVIEW_DIR = path.join(ROOT, 're_rgds/preview');
fs.mkdirSync(PREVIEW_DIR, { recursive: true });

// Minimal zero-dependency RGBA PNG encoder using node:zlib
const crcTable = new Uint32Array(256);
for (let n = 0; n < 256; n++) {
  let c = n;
  for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
  crcTable[n] = c >>> 0;
}
function crc32(buf) {
  let c = 0xffffffff >>> 0;
  for (let i = 0; i < buf.length; i++) c = (crcTable[(c ^ buf[i]) & 0xff] ^ (c >>> 8)) >>> 0;
  return (c ^ 0xffffffff) >>> 0;
}
function pngChunk(type, data) {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length, 0);
  const t = Buffer.from(type, 'ascii');
  const crcBuf = Buffer.alloc(4);
  crcBuf.writeUInt32BE(crc32(Buffer.concat([t, data])), 0);
  return Buffer.concat([len, t, data, crcBuf]);
}
function encodeRgbaPng(width, height, rgba) {
  const raw = Buffer.alloc((width * 4 + 1) * height);
  for (let y = 0; y < height; y++) {
    const rowStart = y * (width * 4 + 1);
    raw[rowStart] = 0; // filter None
    rgba.copy(raw, rowStart + 1, y * width * 4, (y + 1) * width * 4);
  }
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8; // bit depth
  ihdr[9] = 6; // RGBA
  ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
  const sig = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
  const idat = zlib.deflateSync(raw);
  return Buffer.concat([sig, pngChunk('IHDR', ihdr), pngChunk('IDAT', idat), pngChunk('IEND', Buffer.alloc(0))]);
}

function loadSpritePack(filePath) {
  const b = fs.readFileSync(filePath);
  const totalCount = b.readUInt32LE(0);
  const counts = [];
  for (let i = 0; i < 6; i++) counts.push(b.readUInt16LE(4 + i * 2));
  const chunks = new Array(totalCount);
  for (let i = 0; i < totalCount; i++) {
    const o0 = 16 + i * 3;
    const o1 = 16 + (i + 1) * 3;
    const v0 = b[o0] | (b[o0 + 1] << 8) | (b[o0 + 2] << 16);
    const v1 = b[o1] | (b[o1 + 1] << 8) | (b[o1 + 2] << 16);
    const raw = b.subarray(v0 & 0x7fffff, v1 & 0x7fffff);
    chunks[i] = (v0 & 0x800000) !== 0 ? decodeLzma1Raw(raw, 14, raw.subarray(1, 6), raw.readUInt32LE(6)) : raw;
  }
  return { totalCount, counts, chunks };
}

function rgb565ToRgbaTuple(c, key = 0x2484) {
  if (c === key) return [0, 0, 0, 0];
  const r = Math.round(((c >> 11) & 0x1f) * 255 / 31);
  const g = Math.round(((c >> 5) & 0x3f) * 255 / 63);
  const b = Math.round((c & 0x1f) * 255 / 31);
  return [r, g, b, 255];
}

function parsePaletteChunk(chunk) {
  const count = chunk[0];
  const pal = new Uint16Array(256).fill(0x2484);
  for (let i = 0; i < count && 1 + i * 2 + 1 < chunk.length; i++) {
    pal[i] = chunk.readUInt16LE(1 + i * 2);
  }
  return pal;
}

function decodeSpriteRgba(chunk, sharedPal) {
  if (!chunk || chunk.length < 8) return null;
  const fmt = chunk[0], w = chunk[1], h = chunk[2];
  const ox = chunk.readInt16LE(3), oy = chunk.readInt16LE(5);
  const rgba = Buffer.alloc(w * h * 4);
  if (fmt === 0x81) {
    const palCount = chunk[7] + 1;
    const pixOff = 8 + palCount * 2;
    for (let p = 0; p < w * h; p++) {
      const byte = chunk[pixOff + (p >> 1)];
      const idx = (p & 1) === 0 ? (byte >> 4) : (byte & 0x0f);
      const c = idx < palCount ? chunk.readUInt16LE(8 + idx * 2) : 0x2484;
      const [r, g, b, a] = rgb565ToRgbaTuple(c);
      rgba[p * 4] = r; rgba[p * 4 + 1] = g; rgba[p * 4 + 2] = b; rgba[p * 4 + 3] = a;
    }
    return { w, h, ox, oy, rgba };
  }
  if (fmt === 0x03 || fmt === 0x83) {
    for (let p = 0; p < w * h; p++) {
      const idx = chunk[8 + p];
      const c = sharedPal ? sharedPal[idx] : 0x2484;
      const [r, g, b, a] = rgb565ToRgbaTuple(c);
      rgba[p * 4] = r; rgba[p * 4 + 1] = g; rgba[p * 4 + 2] = b; rgba[p * 4 + 3] = a;
    }
    return { w, h, ox, oy, rgba };
  }
  if (fmt === 0x01) {
    // 1bpp (b7=0) or 2bpp (b7=3) paletted
    const palCount = chunk[7] + 1;
    const pixOff = 8 + palCount * 2;
    const is1bpp = palCount <= 2;
    for (let p = 0; p < w * h; p++) {
      let idx;
      if (is1bpp) {
        idx = (chunk[pixOff + (p >> 3)] >> (7 - (p & 7))) & 1;
      } else {
        idx = (chunk[pixOff + (p >> 2)] >> (6 - 2 * (p & 3))) & 3;
      }
      const c = idx < palCount ? chunk.readUInt16LE(8 + idx * 2) : 0x2484;
      const [r, g, b, a] = rgb565ToRgbaTuple(c);
      rgba[p * 4] = r; rgba[p * 4 + 1] = g; rgba[p * 4 + 2] = b; rgba[p * 4 + 3] = a;
    }
    return { w, h, ox, oy, rgba };
  }
  return null;
}

function blitRgba(dst, dstW, dstH, spr, dx, dy) {
  if (!spr) return;
  for (let sy = 0; sy < spr.h; sy++) {
    const ty = dy + sy;
    if (ty < 0 || ty >= dstH) continue;
    for (let sx = 0; sx < spr.w; sx++) {
      const tx = dx + sx;
      if (tx < 0 || tx >= dstW) continue;
      const si = (sy * spr.w + sx) * 4;
      const a = spr.rgba[si + 3];
      if (a === 0) continue;
      const di = (ty * dstW + tx) * 4;
      dst[di] = spr.rgba[si];
      dst[di + 1] = spr.rgba[si + 1];
      dst[di + 2] = spr.rgba[si + 2];
      dst[di + 3] = 255;
    }
  }
}

function parseMap(filePath) {
  const b = fs.readFileSync(filePath);
  const w = b[2], h = b[3];
  const baseLayer = [];
  let p = 4;
  for (let i = 0; i < w * h; i++) {
    baseLayer.push((b[p] << 8) | b[p + 1]);
    p += 2;
  }
  const totalLayers = b.readUInt16LE(p + 10);
  const featCount = b.readUInt16LE(p + 12);
  p += 14;
  const features = [];
  for (let i = 0; i < featCount; i++) {
    features.push({ x: b[p], y: b[p + 1], flags: b[p + 2], id: b[p + 3] });
    p += 4;
  }
  const sparseLayers = [];
  for (let l = 1; l < totalLayers; l++) {
    const tag = b[p], cnt = b.readUInt16LE(p + 1);
    p += 3;
    const tiles = [];
    for (let j = 0; j < cnt; j++) {
      tiles.push({ x: b[p], y: b[p + 1], attr: b[p + 2], tid: b[p + 3] });
      p += 4;
    }
    sparseLayers.push({ tag, tiles });
  }
  return { w, h, baseLayer, features, sparseLayers };
}

const schema = JSON.parse(fs.readFileSync(path.join(DOCS_DIR, 'gamedata_schema.json'), 'utf8'));
const tilePack = loadSpritePack(path.join(UNPACK_DAT, 'i_tile.dat'));
const featPack = loadSpritePack(path.join(UNPACK_DAT, 'i_mapfeature.dat'));

// Build tile -> palette group (0..5) from i_tile chunks 1459..1464
const tileGroup = new Int8Array(1459).fill(0);
for (let g = 0; g < 6; g++) {
  const c = tilePack.chunks[1459 + g];
  const cnt = c.readUInt16LE(0);
  for (let i = 0; i < cnt; i++) {
    const tid = c.readUInt16LE(2 + i * 2);
    if (tid < 1459) tileGroup[tid] = g;
  }
}

function renderMapToPng(mapId, outName) {
  const info = schema.mapInfos[mapId];
  const colorSet = schema.mapColorSets[info.colorSetId] ?? schema.mapColorSets[0];
  const tilePals = colorSet.tilePalettes.map((cid) => parsePaletteChunk(tilePack.chunks[cid]));
  const featPal0 = parsePaletteChunk(featPack.chunks[colorSet.featurePalettes[0]]);

  const map = parseMap(path.join(UNPACK_DAT, `m${mapId}.dat`));
  const imgW = map.w * 16;
  const imgH = map.h * 16;
  const rgba = Buffer.alloc(imgW * imgH * 4);
  // Fill dark background
  for (let i = 0; i < imgW * imgH; i++) {
    rgba[i * 4] = 16; rgba[i * 4 + 1] = 20; rgba[i * 4 + 2] = 28; rgba[i * 4 + 3] = 255;
  }

  const getTileSprite = (tid) => {
    if (tid >= 1459) return null;
    const grp = tileGroup[tid];
    return decodeSpriteRgba(tilePack.chunks[tid], tilePals[grp]);
  };

  // Base layer
  for (let y = 0; y < map.h; y++) {
    for (let x = 0; x < map.w; x++) {
      const word = map.baseLayer[y * map.w + x];
      const tid = word & 0x0fff;
      const spr = getTileSprite(tid);
      if (spr) blitRgba(rgba, imgW, imgH, spr, x * 16 - spr.ox, y * 16 - spr.oy);
    }
  }

  // Sparse overlay tile layers:
  // - tag 0x11 (L1) holds cliff-edge guide markers (not drawn in-game)
  // - entries with (attr & 0xf0) != 0 are non-tile triggers/spawns/markers
  for (const layer of map.sparseLayers) {
    if (layer.tag === 0x11) continue;
    for (const t of layer.tiles) {
      if ((t.attr & 0xf0) !== 0) continue;
      const tid = ((t.attr & 0x07) << 8) | t.tid;
      const spr = getTileSprite(tid);
      if (spr) blitRgba(rgba, imgW, imgH, spr, t.x * 16 - spr.ox, t.y * 16 - spr.oy);
    }
  }

  // Map features (trees, buildings, statues) from i_mapfeature.dat
  for (const ft of map.features) {
    if (ft.id < featPack.counts[0]) {
      const spr = decodeSpriteRgba(featPack.chunks[ft.id], featPal0);
      if (spr) {
        blitRgba(rgba, imgW, imgH, spr, ft.x * 16 - spr.ox + 8, ft.y * 16 - spr.oy + 16);
      }
    }
  }

  const outPath = path.join(PREVIEW_DIR, outName);
  fs.writeFileSync(outPath, encodeRgbaPng(imgW, imgH, rgba));
  console.log(`Rendered m${mapId} (${info.name}, colorSet=${info.colorSetId}) -> ${outName} (${imgW}x${imgH})`);
}

renderMapToPng(0, 'm0_giant_forest.png');
renderMapToPng(1, 'm1_sacred_tree.png');
renderMapToPng(2, 'm2_carnia.png');
