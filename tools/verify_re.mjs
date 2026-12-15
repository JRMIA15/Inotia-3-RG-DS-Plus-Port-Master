import fs from 'node:fs';
import path from 'node:path';

const ROOT = 'd:/Inotia 3';
const RE = path.join(ROOT, 're_rgds');

function assert(cond, msg) {
  if (!cond) throw new Error(`VERIFY FAILED: ${msg}`);
}

// 1. Validate elf_summary.json
const elf = JSON.parse(fs.readFileSync(path.join(RE, 'docs/elf_summary.json'), 'utf8'));
assert(elf.symbols.totalDynsymEntries === 7896, `Expected 7896 dynsym entries, got ${elf.symbols.totalDynsymEntries}`);
assert(elf.symbols.importsCount === 182, `Expected 182 imports, got ${elf.symbols.importsCount}`);
assert(elf.symbols.jniExportsCount === 40, `Expected 40 JNI exports, got ${elf.symbols.jniExportsCount}`);
assert(elf.elf.neededLibs.length === 6, `Expected 6 DT_NEEDED libs, got ${elf.elf.neededLibs.length}`);

// 2. Validate unpack_manifest.json
const unpack = JSON.parse(fs.readFileSync(path.join(RE, 'docs/unpack_manifest.json'), 'utf8'));
assert(unpack.totalFiles === 464, `Expected 464 game_res files, got ${unpack.totalFiles}`);
assert(unpack.stats.lzmaTotal === 245 && unpack.stats.lzmaOk === 245 && unpack.stats.lzmaFailed === 0,
  `LZMA stats mismatch: ${JSON.stringify(unpack.stats)}`);
assert(unpack.stats.uncompressedCopied === 2, `Expected 2 uncompressed .dat/.pngi, got ${unpack.stats.uncompressedCopied}`);
assert(unpack.stats.pngVerified === 36, `Expected 36 PNGs, got ${unpack.stats.pngVerified}`);
assert(unpack.stats.oggVerified === 180, `Expected 180 OGGs, got ${unpack.stats.oggVerified}`);
assert(unpack.stats.fntCopied === 1, `Expected 1 font.fnt, got ${unpack.stats.fntCopied}`);

// 3. Validate formats_summary.json
const fmt = JSON.parse(fs.readFileSync(path.join(RE, 'docs/formats_summary.json'), 'utf8'));
assert(fmt.pngi.length === 11 && fmt.pngi.every((p) => p.exactSize && p.oob === 0), 'PNGI check failed');
assert(fmt.maps.totalFiles === 214 && fmt.maps.exactParsed === 214, `Maps check failed: ${fmt.maps.exactParsed}/${fmt.maps.totalFiles}`);
assert(fmt.mapPack.count === 221 && fmt.mapPack.exactEnd === true, 'map.dat check failed');
assert(fmt.gameDat.tableCount === 88 && fmt.gameDat.fixedTablesExact === 88 && fmt.gameDat.exactEnd === true, 'game.dat check failed');
assert(fmt.memoryText.length === 7 && fmt.memoryText.every((m) => m.firstOffsetMatchesHeaderEnd), 'memorytext check failed');
assert(fmt.spritePacks.length === 13 && fmt.spritePacks.every((s) => s.countsSumMatchesTotal && s.endOffsetMatchesFileSize), 'i_*.dat check failed');
assert(fmt.font.glyphCount === 330, `Expected 330 font glyphs, got ${fmt.font.glyphCount}`);

// 4. Validate gamedata_schema.json (Phase 2)
const gd = JSON.parse(fs.readFileSync(path.join(RE, 'docs/gamedata_schema.json'), 'utf8'));
assert(gd.tableCount === 88 && gd.tables.length === 88, `Expected 88 tables in gamedata_schema.json, got ${gd.tableCount}`);
assert(gd.charClasses.length === 6, `Expected 6 charClasses, got ${gd.charClasses.length}`);
assert(gd.mapColorSets.length === 8, `Expected 8 mapColorSets, got ${gd.mapColorSets.length}`);
assert(gd.mapInfos.length === 221, `Expected 221 mapInfos, got ${gd.mapInfos.length}`);
assert(gd.bgmList.filter((b) => b.oggExists).length === 12, 'Expected 12 verified BGM .ogg.jpg files');

// 5. Validate rendered map preview PNGs (Phase 2)
const expectedPreviews = [
  { file: 'preview/m0_giant_forest.png', w: 48 * 16, h: 48 * 16 },
  { file: 'preview/m1_sacred_tree.png', w: 20 * 16, h: 36 * 16 },
  { file: 'preview/m2_carnia.png', w: 30 * 16, h: 30 * 16 },
];
const pngSig = Buffer.from([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
for (const pv of expectedPreviews) {
  const full = path.join(RE, pv.file);
  assert(fs.existsSync(full), `Missing preview PNG: re_rgds/${pv.file}`);
  const pb = fs.readFileSync(full);
  assert(pb.subarray(0, 8).equals(pngSig), `Invalid PNG signature: ${pv.file}`);
  const iw = pb.readUInt32BE(16);
  const ih = pb.readUInt32BE(20);
  assert(iw === pv.w && ih === pv.h, `Preview ${pv.file} dimensions ${iw}x${ih} != ${pv.w}x${pv.h}`);
  assert(pb.length > 50000, `Preview ${pv.file} unexpectedly small (${pb.length} bytes)`);
}

// 6. Validate all expected deliverables exist & C++ local #includes resolve
const expectedFiles = [
  'docs/SYMBOLS_AND_SUBSYSTEMS.md',
  'docs/JNI_CONTRACT.md',
  'docs/ASSET_FORMATS.md',
  'docs/BANANAOS_ARCHITECTURE.md',
  'docs/GAMEDATA_SCHEMA.md',
  'docs/RGDS_DUALSCREEN_UI_DESIGN.md',
  'docs/elf_summary.json',
  'docs/unpack_manifest.json',
  'docs/formats_summary.json',
  'docs/gamedata_schema.json',
  'tools/analyze_elf.mjs',
  'tools/unpack_assets.mjs',
  'tools/inspect_formats.mjs',
  'tools/extract_gamedata.mjs',
  'tools/render_map_png.mjs',
  'tools/verify_re.mjs',
  'engine/CMakeLists.txt',
  'engine/cmake/toolchain-aarch64.cmake',
  'engine/src/lzma_com2us.hpp',
  'engine/src/lzma_com2us.cpp',
  'engine/src/asset_formats.hpp',
  'engine/src/asset_formats.cpp',
  'engine/src/game_database.hpp',
  'engine/src/game_database.cpp',
  'engine/src/tile_renderer.hpp',
  'engine/src/tile_renderer.cpp',
  'engine/src/audio_manager.hpp',
  'engine/src/audio_manager.cpp',
  'engine/src/bitmap_text.hpp',
  'engine/src/bitmap_text.cpp',
  'engine/src/party_system.hpp',
  'engine/src/party_system.cpp',
  'engine/src/hud_bottom.hpp',
  'engine/src/hud_bottom.cpp',
  'engine/src/dual_screen.hpp',
  'engine/src/dual_screen.cpp',
  'engine/src/input_rgds.hpp',
  'engine/src/input_rgds.cpp',
  'engine/src/main.cpp',
  'portmaster/Inotia3.sh',
  'portmaster/inotia3/port.json',
  'portmaster/Dockerfile.aarch64',
  'portmaster/BUILD_BANANAOS.md',
];

for (const rel of expectedFiles) {
  const full = path.join(RE, rel);
  assert(fs.existsSync(full), `Missing file: re_rgds/${rel}`);
  assert(fs.statSync(full).size > 0, `Empty file: re_rgds/${rel}`);
}

// Verify C++ local includes & CMakeLists.txt source references
const cmake = fs.readFileSync(path.join(RE, 'engine/CMakeLists.txt'), 'utf8');
const cppSources = [
  'src/main.cpp',
  'src/lzma_com2us.cpp',
  'src/asset_formats.cpp',
  'src/game_database.cpp',
  'src/tile_renderer.cpp',
  'src/audio_manager.cpp',
  'src/bitmap_text.cpp',
  'src/party_system.cpp',
  'src/hud_bottom.cpp',
  'src/dual_screen.cpp',
  'src/input_rgds.cpp',
];
for (const src of cppSources) {
  assert(cmake.includes(src), `CMakeLists.txt missing ${src}`);
  const content = fs.readFileSync(path.join(RE, 'engine', src), 'utf8');
  for (const m of content.matchAll(/#include\s+"([^"]+)"/g)) {
    const incPath = path.join(RE, 'engine/src', m[1]);
    assert(fs.existsSync(incPath), `Broken #include "${m[1]}" in ${src}`);
  }
}

// Normalize Inotia3.sh to LF line endings for Linux/BananaOS
const shPath = path.join(RE, 'portmaster/Inotia3.sh');
const shTxt = fs.readFileSync(shPath, 'utf8').replace(/\r\n/g, '\n');
fs.writeFileSync(shPath, shTxt, 'utf8');
assert(!fs.readFileSync(shPath, 'utf8').includes('\r'), 'Inotia3.sh must have LF line endings');

// Validate port.json
const portJson = JSON.parse(fs.readFileSync(path.join(RE, 'portmaster/inotia3/port.json'), 'utf8'));
assert(Array.isArray(portJson.attr?.arch) && portJson.attr.arch.includes('aarch64'), 'port.json missing aarch64 arch');

console.log('ALL PHASE 2 RE_RGDS VERIFICATION CHECKS PASSED!');
console.log({
  elfSymbols: elf.symbols.totalDynsymEntries,
  lzmaUnpacked: `${unpack.stats.lzmaOk}/${unpack.stats.lzmaTotal} (+${unpack.stats.uncompressedCopied} raw)`,
  mapsParsed: `${fmt.maps.exactParsed}/${fmt.maps.totalFiles}`,
  gameDatTables: `${gd.tableCount}/88`,
  bgmVerified: `${gd.bgmList.filter((b) => b.oggExists).length}/12`,
  previewsVerified: `${expectedPreviews.length}/${expectedPreviews.length}`,
  deliverableFilesChecked: expectedFiles.length,
});
