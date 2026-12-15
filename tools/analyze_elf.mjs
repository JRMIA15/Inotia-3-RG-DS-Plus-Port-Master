import fs from 'node:fs';
import path from 'node:path';

const ROOT = 'd:/Inotia 3';
const SO_PATH = path.join(ROOT, 'apktool/lib/armeabi/libgame.so');
const OUT_DIR = path.join(ROOT, 're_rgds/docs');
fs.mkdirSync(OUT_DIR, { recursive: true });

const buf = fs.readFileSync(SO_PATH);

// Parse ELF32 Header
const e_type = buf.readUInt16LE(16);
const e_machine = buf.readUInt16LE(18);
const e_version = buf.readUInt32LE(20);
const e_entry = buf.readUInt32LE(24);
const e_phoff = buf.readUInt32LE(28);
const e_shoff = buf.readUInt32LE(32);
const e_flags = buf.readUInt32LE(36);
const e_phentsize = buf.readUInt16LE(42);
const e_phnum = buf.readUInt16LE(44);
const e_shentsize = buf.readUInt16LE(46);
const e_shnum = buf.readUInt16LE(48);
const e_shstrndx = buf.readUInt16LE(50);

const shstrOff = buf.readUInt32LE(e_shoff + e_shstrndx * e_shentsize + 16);
const readZStr = (off) => {
  let end = off;
  while (end < buf.length && buf[end] !== 0) end++;
  return buf.slice(off, end).toString('utf8');
};

const sections = [];
for (let i = 0; i < e_shnum; i++) {
  const o = e_shoff + i * e_shentsize;
  sections.push({
    index: i,
    name: readZStr(shstrOff + buf.readUInt32LE(o)),
    type: buf.readUInt32LE(o + 4),
    flags: buf.readUInt32LE(o + 8),
    addr: buf.readUInt32LE(o + 12),
    offset: buf.readUInt32LE(o + 16),
    size: buf.readUInt32LE(o + 20),
    link: buf.readUInt32LE(o + 24),
    entsize: buf.readUInt32LE(o + 36),
  });
}

const secMap = Object.fromEntries(sections.map((s) => [s.name, s]));
const dynsym = secMap['.dynsym'];
const dynstr = secMap['.dynstr'];
const rodata = secMap['.rodata'];

// Parse DT_NEEDED from .dynamic
const dynSec = secMap['.dynamic'];
const neededLibs = [];
for (let o = dynSec.offset; o < dynSec.offset + dynSec.size; o += 8) {
  const tag = buf.readInt32LE(o);
  const val = buf.readUInt32LE(o + 4);
  if (tag === 0) break;
  if (tag === 1) neededLibs.push(readZStr(dynstr.offset + val));
}

// Parse .dynsym
const symCount = dynsym.size / dynsym.entsize;
const imports = [];
const exportedFuncs = [];
const exportedObjs = [];

for (let i = 1; i < symCount; i++) {
  const o = dynsym.offset + i * dynsym.entsize;
  const st_name = buf.readUInt32LE(o);
  const st_value = buf.readUInt32LE(o + 4);
  const st_size = buf.readUInt32LE(o + 8);
  const st_info = buf[o + 12];
  const st_shndx = buf.readUInt16LE(o + 14);
  const type = st_info & 0xf;
  const bind = st_info >> 4;
  const name = readZStr(dynstr.offset + st_name);

  if (st_shndx === 0) {
    imports.push({ name, type, bind });
  } else if (type === 2) {
    exportedFuncs.push({ name, addr: st_value, size: st_size, bind });
  } else {
    exportedObjs.push({ name, addr: st_value, size: st_size, type, bind });
  }
}

// Categorize imports
const importCats = {
  GLESv1_CM: [],
  pthread: [],
  posix_fs: [],
  posix_net: [],
  libdl: [],
  liblog: [],
  libm: [],
  libc_cxx_other: [],
};

const netSet = new Set(['inet_ntoa', 'inet_addr', 'getaddrinfo', 'freeaddrinfo', 'select', 'getsockopt', 'recvfrom', 'send', 'socket', 'fcntl', 'connect']);
const fsSet = new Set(['fopen', 'fclose', 'fwrite', 'fread', 'fgetc', 'fgets', 'feof', 'open', 'close', 'read', 'write', 'lseek', 'stat', 'fstat', 'lstat', 'statfs', 'opendir', 'readdir', 'closedir', 'mkdir', 'rename', 'unlink', 'remove', 'fsync', 'dup']);
const mathSet = new Set(['sin', 'cos', 'pow', '__isinf']);

for (const imp of imports) {
  const n = imp.name;
  if (n.startsWith('gl')) importCats.GLESv1_CM.push(n);
  else if (n.startsWith('pthread_')) importCats.pthread.push(n);
  else if (fsSet.has(n)) importCats.posix_fs.push(n);
  else if (netSet.has(n)) importCats.posix_net.push(n);
  else if (['dlopen', 'dlsym', 'dlclose'].includes(n)) importCats.libdl.push(n);
  else if (n.startsWith('__android_log')) importCats.liblog.push(n);
  else if (mathSet.has(n)) importCats.libm.push(n);
  else importCats.libc_cxx_other.push(n);
}

// Group exported functions by subsystem
const groups = {};
for (const f of exportedFuncs) {
  let key;
  if (f.name.startsWith('Java_')) {
    key = 'JNI_Java';
  } else if (f.name.startsWith('_Z')) {
    const m = f.name.match(/^_Z(?:N)?(\d+)([A-Za-z0-9_]+)/);
    key = m ? 'C++:' + m[2].slice(0, parseInt(m[1], 10)) : 'C++:other';
  } else if (f.name.includes('_')) {
    key = f.name.split('_')[0];
  } else {
    key = '(no_prefix)';
  }
  if (!groups[key]) groups[key] = [];
  groups[key].push(f);
}

// Scan .rodata for ASCII strings >= 4 chars
const roStrings = [];
let cur = [];
let startOff = rodata.offset;
for (let i = rodata.offset; i < rodata.offset + rodata.size; i++) {
  const b = buf[i];
  if ((b >= 0x20 && b <= 0x7e) || b === 0x09 || b === 0x0a) {
    if (cur.length === 0) startOff = i;
    cur.push(b);
  } else {
    if (b === 0 && cur.length >= 4) {
      roStrings.push({
        offset: startOff,
        vaddr: rodata.addr + (startOff - rodata.offset),
        str: Buffer.from(cur).toString('ascii'),
      });
    }
    cur = [];
  }
}

const jniClassStrings = roStrings.filter((s) => /com\/com2us|java\/lang|android\//.test(s.str));
const jniSigStrings = roStrings.filter((s) => /^\([A-Za-z0-9/;\[$]*\)[A-Za-z0-9/;\[$V]+$/.test(s.str));
const assetStrings = roStrings.filter((s) => /\.(dat|png|ogg|pngi|fnt)(\.jpg)?$/i.test(s.str) || /game_res/.test(s.str));
const jniExports = exportedFuncs.filter((f) => f.name.startsWith('Java_'));

// Check WrapperJinterface, WrapperRenderer, SoundManager methods referenced
const javaWrapperFiles = [
  'sources/com/com2us/wrapper/WrapperJinterface.java',
  'sources/com/com2us/wrapper/WrapperRenderer.java',
  'sources/com/com2us/wrapper/SoundManager.java',
  'sources/com/com2us/wrapper/WrapperEventHandler.java',
  'sources/com/com2us/wrapper/WrapperProtection.java',
  'sources/com/com2us/inotia3/normal/freefull/google/global/android/common/MainActivity.java',
];
const javaNativeDecls = [];
for (const rel of javaWrapperFiles) {
  const txt = fs.readFileSync(path.join(ROOT, rel), 'utf8');
  const lines = txt.split(/\r?\n/);
  lines.forEach((line, idx) => {
    if (/\bnative\b/.test(line)) {
      javaNativeDecls.push({ file: rel, line: idx + 1, decl: line.trim() });
    }
  });
}

// Read key constants from jGetOriginalWidth / Height / BPP
// jGetOriginalWidth @ 0x59bc4 (Thumb): ldr r3, [pc, #4]; add r3, pc; ldr r0, [r3, #0x10]; bx lr
// Let's inspect .data / .bss around the referenced literal!
const readU32AtVaddr = (vaddr) => {
  for (const s of sections) {
    if (s.type !== 8 && vaddr >= s.addr && vaddr < s.addr + s.size) {
      return buf.readUInt32LE(s.offset + (vaddr - s.addr));
    }
  }
  return null;
};

const summary = {
  binary: 'apktool/lib/armeabi/libgame.so',
  fileSize: buf.length,
  elf: {
    class: 'ELF32',
    machine: e_machine === 40 ? 'ARM (EM_ARM=40)' : e_machine,
    neededLibs,
    sectionCount: sections.length,
    sections: sections.map((s) => ({ name: s.name, addr: '0x' + s.addr.toString(16), offset: '0x' + s.offset.toString(16), size: s.size })),
  },
  symbols: {
    totalDynsymEntries: symCount,
    importsCount: imports.length,
    exportedFuncsCount: exportedFuncs.length,
    exportedObjsCount: exportedObjs.length,
    jniExportsCount: jniExports.length,
  },
  importCategories: importCats,
  jniExports: jniExports.map((f) => ({ name: f.name, addr: '0x' + f.addr.toString(16), size: f.size })),
  javaNativeDecls,
  subsystems: Object.entries(groups)
    .map(([name, list]) => ({ name, count: list.length, totalBytes: list.reduce((a, b) => a + b.size, 0) }))
    .sort((a, b) => b.count - a.count),
  rodata: {
    totalStrings: roStrings.length,
    jniClassStrings: jniClassStrings.map((s) => s.str),
    jniSigStrings: [...new Set(jniSigStrings.map((s) => s.str))],
    assetStrings: [...new Set(assetStrings.map((s) => s.str))],
  },
};

fs.writeFileSync(path.join(OUT_DIR, 'elf_summary.json'), JSON.stringify(summary, null, 2));

// Write SYMBOLS_AND_SUBSYSTEMS.md
const subLines = summary.subsystems.slice(0, 60).map((s) => `| \`${s.name}\` | ${s.count} | ${s.totalBytes.toLocaleString()} B |`).join('\n');
const symDoc = `# \`libgame.so\` Symbols & Subsystems Analysis

- **Binary:** \`apktool/lib/armeabi/libgame.so\` (${buf.length.toLocaleString()} bytes)
- **Architecture:** ELF32, ARM (\`EM_ARM = 40\`), soft-float EABI (\`armeabi\`)
- **Total \`.dynsym\` entries:** ${symCount} (${imports.length} imports, ${exportedFuncs.length} exported functions, ${exportedObjs.length} exported objects)
- **Dynamic dependencies (\`DT_NEEDED\`):** ${neededLibs.map((l) => `\`${l}\``).join(', ')}

## 1. Imported Native Symbols (${imports.length})

| Category | Count | Symbols |
|---|---:|---|
${Object.entries(importCats).map(([k, v]) => `| \`${k}\` | ${v.length} | ${v.map((x) => `\`${x}\``).join(', ')} |`).join('\n')}

## 2. Exported Engine & Game Subsystems (Top 60 of ${summary.subsystems.length})

| Prefix / Namespace | Functions | Code Size |
|---|---:|---:|
${subLines}

## 3. Key Graphics & Engine Entry Points

- **OpenGL ES 1.1 Renderer:** \`CSOGL_*\` (${groups.CSOGL?.length || 0} funcs) + \`GRP_*\` (${groups.GRP?.length || 0} funcs) + \`GRPX_*\` (${groups.GRPX?.length || 0} funcs)
- **LZMA1 Decompression:** \`LZMA_GetDecodeSize\`, \`LZMA_DecodeEx\`, \`LzmaDecodeProperties\`, \`LzmaDecode\`, \`LZMA_Compression_Decode\`
- **Map & World:** \`MAP_*\` (${groups.MAP?.length || 0} funcs) + \`MAPSYSTEM_*\` (${groups.MAPSYSTEM?.length || 0} funcs)
- **Database / Tables:** \`EXCELDATA_*\` (${groups.EXCELDATA?.length || 0} funcs)
- **Audio:** \`SOUNDSYSTEM_*\` (${groups.SOUNDSYSTEM?.length || 0} funcs)
- **Gameplay:** \`GAMESTATE_*\` (${groups.GAMESTATE?.length || 0}), \`CHAR_*\` (${groups.CHAR?.length || 0}), \`CHARBOSS_*\` (${groups.CHARBOSS?.length || 0}), \`ITEMSYSTEM_*\` (${groups.ITEMSYSTEM?.length || 0}), \`QUESTSYSTEM_*\` (${groups.QUESTSYSTEM?.length || 0}), \`PARTY_*\` (${groups.PARTY?.length || 0})

## 4. Asset References Found in \`.rodata\`

${summary.rodata.assetStrings.map((s) => `- \`${s}\``).join('\n')}
`;
fs.writeFileSync(path.join(OUT_DIR, 'SYMBOLS_AND_SUBSYSTEMS.md'), symDoc);

// Write JNI_CONTRACT.md
const jniDoc = `# Inotia 3 JNI Contract (\`libgame.so\` <-> Java Wrapper)

## 1. Java -> C Native Exports in \`libgame.so\` (${jniExports.length} functions)

| Exported Symbol | Address | Size | Notes / RG DS Plus + BananaOS Role |
|---|---:|---:|---|
${jniExports.map((f) => {
  let role = 'Keep/Stub';
  if (f.name.includes('WrapperRenderer')) role = 'Core lifecycle/frame loop (Required)';
  else if (f.name.includes('WrapperJinterface')) role = 'Input/Text/Notice callbacks';
  else if (f.name.includes('activeuser') || f.name.includes('inapp') || f.name.includes('mercury') || f.name.includes('offerwall') || f.name.includes('HubBridge') || f.name.includes('WrapperProtection') || f.name.includes('ADStop') || f.name.includes('MarketSelect')) {
    role = 'Ads / IAP / DRM / Hive (Bypass/Stub offline)';
  }
  return `| \`${f.name}\` | \`0x${f.addr.toString(16)}\` | ${f.size} | ${role} |`;
}).join('\n')}

## 2. Java \`native\` Declarations Scanned from \`sources/\`

${javaNativeDecls.map((d) => `- \`${d.file}:${d.line}\` — \`${d.decl}\``).join('\n')}

## 3. C -> Java JNI Class / String Lookups in \`.rodata\`

### Class & Package References
${summary.rodata.jniClassStrings.map((s) => `- \`${s}\``).join('\n')}

### JNI Method Signatures Referenced
${summary.rodata.jniSigStrings.map((s) => `- \`${s}\``).join('\n')}
`;
fs.writeFileSync(path.join(OUT_DIR, 'JNI_CONTRACT.md'), jniDoc);

console.log('ELF analysis complete:');
console.log('  Imports:', imports.length, '| Exported funcs:', exportedFuncs.length, '| JNI exports:', jniExports.length);
console.log('  .rodata strings:', roStrings.length, '| asset refs:', summary.rodata.assetStrings.length);
console.log('  Outputs written to', OUT_DIR);
