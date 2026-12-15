#pragma once

#include "asset_formats.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace inotia3 {

/// All 88 table indices in `game.dat`, verified 1-to-1 against `*_pData` globals in `libgame.so`.
enum class TableId : uint32_t {
    CHARCLASSBASE = 0,
    STATUSINFOBASE = 1,
    STATUSASSIGNBASE = 2,
    STATUSDICEBASE = 3,
    ATTRINITBASE = 4,
    PORTRAITBASE = 5,
    CHARACTERSTATEBASE = 6,
    CHARACTERSTATECHANGEBASE = 7,
    CONDITIONBASE = 8,
    EXPRESSBASE = 9,
    CONSTBASE = 10,
    STATUSBASE = 11,
    ITEMDATABASE = 12,
    ITEMCLASSBASE = 13,
    ITEMWEAPONBASE = 14,
    ITEMDEFENSEBASE = 15,
    ITEMGRADEBASE = 16,
    ITEMSTATICBASE = 17,
    ITEMRECOVERBASE = 18,
    ITEMBUFFBASE = 19,
    ITEMOPTINFOBASE = 20,
    ITEMSTATICOPTBASE = 21,
    ITEMOPTIONDECISIONBASE = 22,
    DEALINFOBASE = 23,
    MIXTUREBASE = 24,
    ACTDATABASE = 25,
    ACTUNITBASE = 26,
    ACTTRANSMITBASE = 27,
    BUFFDATABASE = 28,
    BUFFUNITBASE = 29,
    ACTTRANSMIT_ADDBASE = 30,
    SKILLDESCBASE = 31,
    SKILLTRAINBASE = 32,
    CHARACTERCOSTUMEGROUPBASE = 33,
    CHARACTERCOSTUMEBASE = 34,
    CHARACTERCOSTUMEPALETTEBASE = 35,
    IMAGEFILEBASE = 36,
    ACTIVEANIMATIONBASE = 37,
    ANIMATIONAREABASE = 38,
    ANIMATIONTYPEBASE = 39,
    ANIMATIONDEFINEBASE = 40,
    MONSTERCOSTUMEBASE = 41,
    MONSKILLTYPEBASE = 42,
    MONSKILLBASE = 43,
    MONDATABASE = 44,
    QUESTDROPBASE = 45,
    NPCFUNCBASE = 46,
    NPCINFOBASE = 47,
    NPCFUNCLINKBASE = 48,
    NPCDESCBASE = 49,
    NPCABILITYBASE = 50,
    MAPFEATUREINFOBASE = 51,
    MAPCOLORBASE = 52,
    MAPINFOBASE = 53,
    WORLDMAPBASE = 54,
    EVTINFOBASE = 55,
    EVTCONDBASE = 56,
    EVTCMDBASE = 57,
    EVENTDATABASE = 58,
    EFFECTINFOBASE = 59,
    CHOICEBASE = 60,
    QUESTGROUPBASE = 61,
    QUESTINFOBASE = 62,
    QUESTLINKBASE = 63,
    QUESTCOMPLETEBASE = 64,
    QUESTOBJECTCHANGEBASE = 65,
    QUESTPREPAREBASE = 66,
    QUESTREWARDBASE = 67,
    QUESTGENBASE = 68,
    SYMBOLBASE = 69,
    TEXTDATABASE = 70,
    DROPINFOBASE = 71,
    TIPBASE = 72,
    MONSTERDROPBASE = 73,
    DROPMISCBASE = 74,
    DROPEVTBASE = 75,
    SOUNDEFFECTBASE = 76,
    SOUNDBGMBASE = 77,
    SOUNDINFOBASE = 78,
    PMENUINFOBASE = 79,
    HELPTEXTBASE = 80,
    MAXLEVELBASE = 81,
    INSTALLBASE = 82,
    DARKDEVILBASE = 83,
    CASHITEMGROUPBASE = 84,
    ITEMPACKBASE = 85,
    PORTALINFOBASE = 86,
    ITEMDESCBASE = 87,
};

struct CharClassInfo {
    uint16_t id = 0;
    std::string name;
    std::string desc;
    std::array<uint8_t, 13> rawStats{};
};

struct SkillInfo {
    uint8_t classId = 0;
    uint8_t actId = 0;
    uint8_t unlockLevel = 1;
    uint16_t iconId = 0;
    int mpCost = 10;
    float cooldownSec = 3.0f;
    std::string name;
};

struct MapColorSet {
    std::array<uint16_t, 6> tilePalettes{};
    std::array<uint16_t, 2> featurePalettes{};
};

struct MapInfo {
    uint16_t mapId = 0;
    std::string name;
    uint8_t flags = 0;
    uint8_t colorSetId = 0;
    uint8_t worldNodeId = 255;
    uint8_t field5 = 0;
    int16_t ambientSfxId = -1;
    uint8_t bgmId = 255;
    uint8_t regionOrArea = 0;
};

class GameDatabase {
public:
    bool load(const std::string& resDir);

    const std::vector<CharClassInfo>& charClasses() const { return classes_; }
    const std::vector<SkillInfo>& activeSkillsForClass(uint8_t classId) const;
    const MapColorSet& mapColorSet(uint8_t colorSetId) const;
    const MapInfo& mapInfo(uint16_t mapId) const;
    size_t mapCount() const { return mapInfos_.size(); }

    const std::string& mapName(uint16_t mapId) const;
    std::string bgmFilename(uint8_t bgmId) const;
    std::string sfxFilename(int16_t sfxId) const;
    const std::string& itemName(uint16_t itemId) const;
    int itemIconId(uint16_t itemId) const;
    const std::string& actName(uint16_t actId) const;
    int skillAtlasIndexForAct(uint16_t actId) const;
    const std::string& monsterName(uint16_t monId) const;
    const std::string& npcName(uint16_t npcId) const;
    const std::string& questName(uint16_t questId) const;

    const GameTable* table(TableId id) const;

private:
    GameDat gameDat_;
    MemoryText textEn_;
    MemoryText textEng_;
    std::vector<CharClassInfo> classes_;
    std::array<std::vector<SkillInfo>, 6> classSkills_;
    std::unordered_map<uint16_t, uint16_t> skillAtlasByActId_;
    std::vector<MapColorSet> colorSets_;
    std::vector<MapInfo> mapInfos_;
    std::vector<std::string> bgmNames_;
    std::vector<std::string> sfxNames_;

    static uint16_t readU16LE(const uint8_t* p);
    static int16_t readI16LE(const uint8_t* p);
};

} // namespace inotia3
