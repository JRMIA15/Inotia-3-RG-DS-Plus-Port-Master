import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';

const ROOT = 'd:/Inotia 3';
const RES_DIR = path.join(ROOT, 'apktool/assets/common/game_res');
const UNPACK_DIR = path.join(ROOT, 're_rgds/unpacked');
const MANIFEST_PATH = path.join(ROOT, 're_rgds/docs/unpack_manifest.json');

// Pure-JS LZMA1 Decoder (RangeDecoder + BitTree + Literal + Match/Rep/Len/Pos)
// Uses >>> 0 on all 32-bit unsigned values to avoid JS signed int32 pitfalls.
const kNumBitModelTotalBits = 11;
const kBitModelTotal = 1 << kNumBitModelTotalBits; // 2048
const kNumMoveBits = 5;
const kTopValue = 1 << 24;

const kNumPosBitsMax = 4;
const kNumStates = 12;
const kNumLenToPosStates = 4;
const kNumAlignBits = 4;
const kStartPosModelIndex = 4;
const kEndPosModelIndex = 14;
const kNumFullDistances = 1 << (kEndPosModelIndex >> 1); // 128
const kMatchMinLen = 2;

function getLenToPosState(len) {
  const l = len - kMatchMinLen;
  return l < kNumLenToPosStates ? l : kNumLenToPosStates - 1;
}

class RangeDecoder {
  constructor(buf, offset) {
    this.buf = buf;
    this.pos = offset;
    this.range = 0xffffffff >>> 0;
    this.code = 0;
    // LZMA stream starts with 1 ignored byte (0x00) + 4 bytes big-endian code
    this.pos++; // skip first byte
    for (let i = 0; i < 4; i++) {
      this.code = ((this.code << 8) | (this.buf[this.pos++] ?? 0)) >>> 0;
    }
  }

  normalize() {
    if (this.range < kTopValue) {
      this.range = (this.range << 8) >>> 0;
      this.code = ((this.code << 8) | (this.buf[this.pos++] ?? 0)) >>> 0;
    }
  }

  decodeBit(probs, idx) {
    const prob = probs[idx];
    const bound = ((this.range >>> kNumBitModelTotalBits) * prob) >>> 0;
    let bit;
    if (this.code < bound) {
      this.range = bound;
      probs[idx] = prob + ((kBitModelTotal - prob) >>> kNumMoveBits);
      bit = 0;
    } else {
      this.range = (this.range - bound) >>> 0;
      this.code = (this.code - bound) >>> 0;
      probs[idx] = prob - (prob >>> kNumMoveBits);
      bit = 1;
    }
    this.normalize();
    return bit;
  }

  decodeDirectBits(numBits) {
    let res = 0;
    for (let i = numBits; i > 0; i--) {
      this.range >>>= 1;
      const t = ((this.code - this.range) >>> 31); // 1 if code < range, 0 if code >= range
      if (t === 0) {
        this.code = (this.code - this.range) >>> 0;
        res = (res << 1) | 1;
      } else {
        res = res << 1;
      }
      this.normalize();
    }
    return res;
  }

  decodeBitTree(probs, offset, numBits) {
    let m = 1;
    for (let i = 0; i < numBits; i++) {
      m = (m << 1) | this.decodeBit(probs, offset + m);
    }
    return m - (1 << numBits);
  }

  decodeReverseBitTree(probs, offset, numBits) {
    let m = 1;
    let symbol = 0;
    for (let i = 0; i < numBits; i++) {
      const bit = this.decodeBit(probs, offset + m);
      m = (m << 1) | bit;
      symbol |= bit << i;
    }
    return symbol;
  }
}

function makeProbs(len) {
  const a = new Uint16Array(len);
  a.fill(kBitModelTotal >> 1); // 1024
  return a;
}

class LenDecoder {
  constructor() {
    this.choice = makeProbs(2);
    this.low = makeProbs(16 << 3);
    this.mid = makeProbs(16 << 3);
    this.high = makeProbs(256);
  }
  decode(rc, posState) {
    if (rc.decodeBit(this.choice, 0) === 0) {
      return rc.decodeBitTree(this.low, posState << 3, 3);
    }
    if (rc.decodeBit(this.choice, 1) === 0) {
      return 8 + rc.decodeBitTree(this.mid, posState << 3, 3);
    }
    return 16 + rc.decodeBitTree(this.high, 0, 8);
  }
}

export function decodeLzma1Raw(buf, streamOffset, propsBuf, outSize) {
  const prop0 = propsBuf[0];
  if (prop0 >= 9 * 5 * 5) throw new Error(`Invalid LZMA prop byte: ${prop0}`);
  const lc = prop0 % 9;
  const rem = (prop0 / 9) | 0;
  const lp = rem % 5;
  const pb = (rem / 5) | 0;
  const posStateMask = (1 << pb) - 1;
  const literalPosMask = (1 << lp) - 1;

  const rc = new RangeDecoder(buf, streamOffset);
  const out = Buffer.allocUnsafe(outSize);

  const isMatch = makeProbs(kNumStates << kNumPosBitsMax);
  const isRep = makeProbs(kNumStates);
  const isRepG0 = makeProbs(kNumStates);
  const isRepG1 = makeProbs(kNumStates);
  const isRepG2 = makeProbs(kNumStates);
  const isRep0Long = makeProbs(kNumStates << kNumPosBitsMax);

  const posSlotDecoder = Array.from({ length: kNumLenToPosStates }, () => makeProbs(64));
  const posDecoders = makeProbs(1 + kNumFullDistances - kEndPosModelIndex);
  const posAlignDecoder = makeProbs(1 << kNumAlignBits);

  const lenDecoder = new LenDecoder();
  const repLenDecoder = new LenDecoder();

  const litProbs = makeProbs(0x300 << (lc + lp));

  let state = 0;
  let rep0 = 0;
  let rep1 = 0;
  let rep2 = 0;
  let rep3 = 0;
  let outPos = 0;

  while (outPos < outSize) {
    const posState = outPos & posStateMask;
    const statePosIdx = (state << kNumPosBitsMax) + posState;

    if (rc.decodeBit(isMatch, statePosIdx) === 0) {
      // Literal
      const prevByte = outPos > 0 ? out[outPos - 1] : 0;
      const litBase = (((outPos & literalPosMask) << lc) + (prevByte >>> (8 - lc))) * 0x300;
      let symbol = 1;
      if (state >= 7) {
        let matchByte = outPos > rep0 ? out[outPos - rep0 - 1] : 0;
        do {
          const matchBit = (matchByte >>> 7) & 1;
          matchByte = (matchByte << 1) & 0xff;
          const bit = rc.decodeBit(litProbs, litBase + ((1 + matchBit) << 8) + symbol);
          symbol = (symbol << 1) | bit;
          if (matchBit !== bit) break;
        } while (symbol < 0x100);
      }
      while (symbol < 0x100) {
        symbol = (symbol << 1) | rc.decodeBit(litProbs, litBase + symbol);
      }
      out[outPos++] = symbol & 0xff;
      if (state < 4) state = 0;
      else if (state < 10) state -= 3;
      else state -= 6;
    } else {
      let len;
      if (rc.decodeBit(isRep, state) === 1) {
        if (rc.decodeBit(isRepG0, state) === 0) {
          if (rc.decodeBit(isRep0Long, statePosIdx) === 0) {
            state = state < 7 ? 9 : 11;
            const b = outPos > rep0 ? out[outPos - rep0 - 1] : 0;
            out[outPos++] = b;
            continue;
          }
        } else {
          let dist;
          if (rc.decodeBit(isRepG1, state) === 0) {
            dist = rep1;
          } else {
            if (rc.decodeBit(isRepG2, state) === 0) {
              dist = rep2;
            } else {
              dist = rep3;
              rep3 = rep2;
            }
            rep2 = rep1;
          }
          rep1 = rep0;
          rep0 = dist;
        }
        len = repLenDecoder.decode(rc, posState) + kMatchMinLen;
        state = state < 7 ? 8 : 11;
      } else {
        rep3 = rep2;
        rep2 = rep1;
        rep1 = rep0;
        len = lenDecoder.decode(rc, posState) + kMatchMinLen;
        state = state < 7 ? 7 : 10;
        const posSlot = rc.decodeBitTree(posSlotDecoder[getLenToPosState(len)], 0, 6);
        if (posSlot >= kStartPosModelIndex) {
          const numDirectBits = (posSlot >> 1) - 1;
          let dist = (2 | (posSlot & 1)) << numDirectBits;
          if (posSlot < kEndPosModelIndex) {
            dist += rc.decodeReverseBitTree(posDecoders, dist - posSlot, numDirectBits);
          } else {
            dist += rc.decodeDirectBits(numDirectBits - kNumAlignBits) << kNumAlignBits;
            dist += rc.decodeReverseBitTree(posAlignDecoder, 0, kNumAlignBits);
          }
          rep0 = dist >>> 0;
        } else {
          rep0 = posSlot;
        }
        if (rep0 === 0xffffffff) {
          break; // EOS marker
        }
      }

      const dist = rep0 + 1;
      if (dist > outPos) {
        throw new Error(`Invalid LZMA back-reference dist=${dist} at outPos=${outPos}`);
      }
      for (let i = 0; i < len && outPos < outSize; i++) {
        out[outPos] = out[outPos - dist];
        outPos++;
      }
    }
  }

  return out;
}

function sha256(buf) {
  return crypto.createHash('sha256').update(buf).digest('hex').slice(0, 16);
}

function runUnpack() {
  // Create output directories
  for (const sub of ['dat', 'pngi', 'png']) {
    fs.mkdirSync(path.join(UNPACK_DIR, sub), { recursive: true });
  }

  const files = fs.readdirSync(RES_DIR).sort();
  const manifest = {
    sourceDir: 'apktool/assets/common/game_res',
    totalFiles: files.length,
    stats: {
      lzmaTotal: 0,
      lzmaOk: 0,
      lzmaFailed: 0,
      uncompressedCopied: 0,
      pngVerified: 0,
      oggVerified: 0,
      fntCopied: 0,
    },
    entries: [],
  };

  for (const name of files) {
    const fullPath = path.join(RES_DIR, name);
    const raw = fs.readFileSync(fullPath);

    if (name.endsWith('.ogg.jpg')) {
      const isOgg = raw.slice(0, 4).toString('ascii') === 'OggS';
      if (isOgg) manifest.stats.oggVerified++;
      manifest.entries.push({
        source: name,
        kind: 'ogg',
        compressedSize: raw.length,
        uncompressedSize: raw.length,
        validSignature: isOgg,
        sha256_16: sha256(raw),
        output: null,
      });
    } else if (name.endsWith('.png.jpg')) {
      const isPng = raw.slice(0, 8).equals(Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]));
      let width = null, height = null;
      if (isPng && raw.length >= 24) {
        width = raw.readUInt32BE(16);
        height = raw.readUInt32BE(20);
        manifest.stats.pngVerified++;
      }
      const outName = name.replace(/\.jpg$/, '');
      fs.writeFileSync(path.join(UNPACK_DIR, 'png', outName), raw);
      manifest.entries.push({
        source: name,
        kind: 'png',
        compressedSize: raw.length,
        uncompressedSize: raw.length,
        validSignature: isPng,
        width,
        height,
        sha256_16: sha256(raw),
        output: `re_rgds/unpacked/png/${outName}`,
      });
    } else if (name === 'font.fnt.jpg') {
      fs.writeFileSync(path.join(UNPACK_DIR, 'font.fnt'), raw);
      manifest.stats.fntCopied++;
      manifest.entries.push({
        source: name,
        kind: 'fnt',
        compressedSize: raw.length,
        uncompressedSize: raw.length,
        sha256_16: sha256(raw),
        output: 're_rgds/unpacked/font.fnt',
      });
    } else if (name.endsWith('.dat.jpg') || name.endsWith('.pngi.jpg')) {
      const isPngi = name.endsWith('.pngi.jpg');
      const subDir = isPngi ? 'pngi' : 'dat';
      const outName = name.replace(/\.jpg$/, '');
      const outPath = path.join(UNPACK_DIR, subDir, outName);

      let mode = 'unknown';
      let decoded = null;
      let expectedSize = null;
      let errMsg = null;

      try {
        if (raw[0] === 0x01 && raw[1] === 0x00 && raw[2] === 0x5d) {
          mode = 'com2us_lzma1';
          manifest.stats.lzmaTotal++;
          expectedSize = raw.readUInt32LE(7);
          decoded = decodeLzma1Raw(raw, 15, raw.subarray(2, 7), expectedSize);
          if (decoded.length !== expectedSize) {
            throw new Error(`Size mismatch: got ${decoded.length}, expected ${expectedSize}`);
          }
          manifest.stats.lzmaOk++;
        } else if (name === 'map.dat.jpg' && raw[8] === 0x01 && raw[9] === 0x00 && raw[10] === 0x5d) {
          mode = 'com2us_lzma1_prefixed8';
          manifest.stats.lzmaTotal++;
          expectedSize = raw.readUInt32LE(15);
          decoded = decodeLzma1Raw(raw, 23, raw.subarray(10, 15), expectedSize);
          if (decoded.length !== expectedSize) {
            throw new Error(`Size mismatch: got ${decoded.length}, expected ${expectedSize}`);
          }
          manifest.stats.lzmaOk++;
        } else if (raw[0] === 0x00) {
          mode = 'flag0_raw_payload';
          decoded = raw.subarray(1);
          expectedSize = decoded.length;
          manifest.stats.uncompressedCopied++;
        } else {
          mode = 'raw_unwrapped';
          decoded = raw;
          expectedSize = raw.length;
          manifest.stats.uncompressedCopied++;
        }
        fs.writeFileSync(outPath, decoded);
      } catch (e) {
        errMsg = e.message;
        if (mode.startsWith('com2us_lzma1')) manifest.stats.lzmaFailed++;
      }

      manifest.entries.push({
        source: name,
        kind: isPngi ? 'pngi' : 'dat',
        mode,
        compressedSize: raw.length,
        expectedSize,
        actualSize: decoded ? decoded.length : 0,
        ok: errMsg === null,
        error: errMsg,
        sha256_16: decoded ? sha256(decoded) : null,
        output: `re_rgds/unpacked/${subDir}/${outName}`,
      });
    }
  }

  fs.writeFileSync(MANIFEST_PATH, JSON.stringify(manifest, null, 2));
  console.log('Unpack summary:', JSON.stringify(manifest.stats, null, 2));
  const failures = manifest.entries.filter((e) => e.ok === false);
  if (failures.length > 0) {
    console.error('FAILURES:', failures);
    process.exit(1);
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(new URL(import.meta.url).pathname.replace(/^\/([A-Za-z]:)/, '$1'))) {
  runUnpack();
}
