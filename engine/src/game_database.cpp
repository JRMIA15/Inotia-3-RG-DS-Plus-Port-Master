#include "game_database.hpp"

#include <algorithm>
#include <cstring>

namespace inotia3 {

uint16_t GameDatabase::readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

int16_t GameDatabase::readI16LE(const uint8_t* p) {
    return static_cast<int16_t>(readU16LE(p));
}

bool GameDatabase::load(const std::string& resDir) {
    std::vector<uint8_t> buf;
    if (!loadAssetFile(resDir + "/game.dat.jpg", buf) || !gameDat_.parse(buf)) {
        return false;
    }
    if (loadAssetFile(resDir + "/memorytext_en.dat.jpg", buf)) {
        textEn_.parse(buf);
    }
    if (loadAssetFile(resDir + "/memorytext_e.dat.jpg", buf)) {
        textEng_.parse(buf);
    }

    // Table 0: CHARCLASSBASE (6 x 17B)
    classes_.clear();
    if (const GameTable* t = table(TableId::CHARCLASSBASE); t && t->rowSize >= 4) {
        for (uint32_t r = 0; r < t->rowCount; ++r) {
            const uint8_t* row = &t->data[static_cast<size_t>(r) * t->rowSize];
            CharClassInfo c;
            c.id = static_cast<uint16_t>(r);
            c.name = textEn_.get(readU16LE(row));
            c.desc = textEn_.get(readU16LE(row + 2));
            size_t copyLen = std::min<size_t>(13, t->rowSize - 4);
            if (copyLen > 0) std::memcpy(c.rawStats.data(), row + 4, copyLen);
            classes_.push_back(std::move(c));
        }
    }

    // Tables 32 (SKILLTRAINBASE) + 25 (ACTDATABASE) -> active skills per class (0..5)
    for (auto& vec : classSkills_) vec.clear();
    skillAtlasByActId_.clear();
    const GameTable* tTrain = table(TableId::SKILLTRAINBASE);
    const GameTable* tAct = table(TableId::ACTDATABASE);
    if (tTrain && tAct && tTrain->rowSize >= 9 && tAct->rowSize >= 14) {
        for (uint32_t r = 0; r < tTrain->rowCount; ++r) {
            const uint8_t* tr = &tTrain->data[static_cast<size_t>(r) * tTrain->rowSize];
            uint8_t cls = tr[0];
            uint8_t actId = tr[1];
            uint8_t unlockLvl = tr[4];
            uint8_t slotInClass = tr[8];
            if (cls < 6 && slotInClass < 16) {
                skillAtlasByActId_[actId] = static_cast<uint16_t>((cls << 4) | (slotInClass & 0x0Fu));
            }
            if (cls >= 6 || actId >= tAct->rowCount) continue;
            const uint8_t* ar = &tAct->data[static_cast<size_t>(actId) * tAct->rowSize];
            uint8_t actType = ar[2];
            if (actType == 0) continue; // Passive skill
            SkillInfo sk;
            sk.classId = cls;
            sk.actId = actId;
            sk.unlockLevel = unlockLvl;
            sk.iconId = readU16LE(ar + 12);
            sk.name = textEn_.get(readU16LE(ar));
            // Derive playable preview MP cost & cooldown from ACTDATABASE fields
            uint16_t rawCd = readU16LE(ar + 4);
            sk.cooldownSec = rawCd > 0 ? std::clamp(static_cast<float>(rawCd >> 8), 1.5f, 15.0f) : 4.0f;
            sk.mpCost = 10 + static_cast<int>(classSkills_[cls].size()) * 4;
            if (!sk.name.empty()) {
                classSkills_[cls].push_back(std::move(sk));
            }
        }
    }

    // Table 52: MAPCOLORBASE (8 x 16B)
    colorSets_.clear();
    if (const GameTable* t = table(TableId::MAPCOLORBASE); t && t->rowSize >= 16) {
        for (uint32_t r = 0; r < t->rowCount; ++r) {
            const uint8_t* row = &t->data[static_cast<size_t>(r) * t->rowSize];
            MapColorSet cs;
            for (int k = 0; k < 6; ++k) cs.tilePalettes[k] = readU16LE(row + k * 2);
            for (int k = 0; k < 2; ++k) cs.featurePalettes[k] = readU16LE(row + (6 + k) * 2);
            colorSets_.push_back(cs);
        }
    }

    // Table 76 & 77: SOUNDEFFECTBASE & SOUNDBGMBASE
    sfxNames_.clear();
    if (const GameTable* t = table(TableId::SOUNDEFFECTBASE); t && t->rowSize >= 2) {
        for (uint32_t r = 0; r < t->rowCount; ++r) {
            uint16_t strId = readU16LE(&t->data[static_cast<size_t>(r) * t->rowSize]);
            sfxNames_.push_back(textEng_.get(strId));
        }
    }
    bgmNames_.clear();
    if (const GameTable* t = table(TableId::SOUNDBGMBASE); t && t->rowSize >= 2) {
        for (uint32_t r = 0; r < t->rowCount; ++r) {
            uint16_t strId = readU16LE(&t->data[static_cast<size_t>(r) * t->rowSize]);
            bgmNames_.push_back(textEng_.get(strId));
        }
    }

    // Table 53: MAPINFOBASE (221 x 10B)
    mapInfos_.clear();
    if (const GameTable* t = table(TableId::MAPINFOBASE); t && t->rowSize >= 10) {
        for (uint32_t r = 0; r < t->rowCount; ++r) {
            const uint8_t* row = &t->data[static_cast<size_t>(r) * t->rowSize];
            MapInfo mi;
            mi.mapId = static_cast<uint16_t>(r);
            mi.name = textEn_.get(readU16LE(row));
            mi.flags = row[2];
            mi.colorSetId = row[3];
            mi.worldNodeId = row[4];
            mi.field5 = row[5];
            mi.ambientSfxId = readI16LE(row + 6);
            mi.bgmId = row[8];
            mi.regionOrArea = row[9];
            mapInfos_.push_back(std::move(mi));
        }
    }

    return true;
}

const GameTable* GameDatabase::table(TableId id) const {
    uint32_t idx = static_cast<uint32_t>(id);
    return idx < gameDat_.tables.size() ? &gameDat_.tables[idx] : nullptr;
}

const std::vector<SkillInfo>& GameDatabase::activeSkillsForClass(uint8_t classId) const {
    static const std::vector<SkillInfo> kEmpty;
    return classId < classSkills_.size() ? classSkills_[classId] : kEmpty;
}

const MapColorSet& GameDatabase::mapColorSet(uint8_t colorSetId) const {
    static const MapColorSet kEmpty{};
    if (colorSets_.empty()) return kEmpty;
    return colorSets_[colorSetId < colorSets_.size() ? colorSetId : 0];
}

const MapInfo& GameDatabase::mapInfo(uint16_t mapId) const {
    static const MapInfo kEmpty{};
    return mapId < mapInfos_.size() ? mapInfos_[mapId] : kEmpty;
}

const std::string& GameDatabase::mapName(uint16_t mapId) const {
    return mapInfo(mapId).name;
}

std::string GameDatabase::bgmFilename(uint8_t bgmId) const {
    if (bgmId >= bgmNames_.size() || bgmNames_[bgmId].empty()) return {};
    return bgmNames_[bgmId] + ".ogg.jpg";
}

std::string GameDatabase::sfxFilename(int16_t sfxId) const {
    if (sfxId < 0 || static_cast<size_t>(sfxId) >= sfxNames_.size() || sfxNames_[sfxId].empty()) return {};
    return sfxNames_[sfxId] + ".ogg.jpg";
}

const std::string& GameDatabase::itemName(uint16_t itemId) const {
    static const std::string kEmpty;
    const GameTable* t = table(TableId::ITEMDATABASE);
    if (!t || itemId >= t->rowCount || t->rowSize < 2) return kEmpty;
    return textEn_.get(readU16LE(&t->data[static_cast<size_t>(itemId) * t->rowSize]));
}

int GameDatabase::itemIconId(uint16_t itemId) const {
    const GameTable* t = table(TableId::ITEMDATABASE);
    if (!t || itemId >= t->rowCount || t->rowSize < 9) return -1;
    return static_cast<int>(readU16LE(&t->data[static_cast<size_t>(itemId) * t->rowSize + 7]));
}

const std::string& GameDatabase::actName(uint16_t actId) const {
    static const std::string kEmpty;
    const GameTable* t = table(TableId::ACTDATABASE);
    if (!t || actId >= t->rowCount || t->rowSize < 2) return kEmpty;
    return textEn_.get(readU16LE(&t->data[static_cast<size_t>(actId) * t->rowSize]));
}

int GameDatabase::skillAtlasIndexForAct(uint16_t actId) const {
    auto it = skillAtlasByActId_.find(actId);
    if (it == skillAtlasByActId_.end()) return -1;
    int cls = static_cast<int>((it->second >> 4) & 0x0Fu);
    int slot = static_cast<int>(it->second & 0x0Fu);
    return cls * 16 + slot;
}

const std::string& GameDatabase::monsterName(uint16_t monId) const {
    static const std::string kEmpty;
    const GameTable* t = table(TableId::MONDATABASE);
    if (!t || monId >= t->rowCount || t->rowSize < 2) return kEmpty;
    return textEn_.get(readU16LE(&t->data[static_cast<size_t>(monId) * t->rowSize]));
}

const std::string& GameDatabase::npcName(uint16_t npcId) const {
    static const std::string kEmpty;
    const GameTable* t = table(TableId::NPCINFOBASE);
    if (!t || npcId >= t->rowCount || t->rowSize < 2) return kEmpty;
    return textEn_.get(readU16LE(&t->data[static_cast<size_t>(npcId) * t->rowSize]));
}

const std::string& GameDatabase::questName(uint16_t questId) const {
    static const std::string kEmpty;
    const GameTable* t = table(TableId::QUESTINFOBASE);
    if (!t || questId >= t->rowCount || t->rowSize < 4) return kEmpty;
    return textEn_.get(readU16LE(&t->data[static_cast<size_t>(questId) * t->rowSize + 2]));
}

} // namespace inotia3
