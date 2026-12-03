#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace game {

enum class RelicId : uint8_t {
    None = 0,
    HeartVessel = 1,
    KeenEdge = 2,
    SwiftBoots = 3,
    AegisCrest = 4,
    VampiricFang = 5,
    PrismShield = 6,
    ShockBuckler = 7,
    IronBoots = 8,
    ShadowCloak = 9,
    CrushingGauntlet = 10,
};

inline std::string_view RelicName(RelicId id) {
    switch (id) {
        case RelicId::HeartVessel:
            return "Heart Vessel";
        case RelicId::KeenEdge:
            return "Keen Edge";
        case RelicId::SwiftBoots:
            return "Swift Boots";
        case RelicId::AegisCrest:
            return "Aegis Crest";
        case RelicId::VampiricFang:
            return "Vampiric Fang";
        case RelicId::PrismShield:
            return "Prism Shield";
        case RelicId::ShockBuckler:
            return "Shock Buckler";
        case RelicId::IronBoots:
            return "Iron Boots";
        case RelicId::ShadowCloak:
            return "Shadow Cloak";
        case RelicId::CrushingGauntlet:
            return "Crushing Gauntlet";
        case RelicId::None:
            break;
    }
    return "-";
}

struct GameDataUnit {
    std::string name;
    std::string content;
};

enum class EnemySpriteStyle : uint8_t {
    Generic,
    Slime,
    Archer,
    Knight,
    Boss,
};

struct EnemyDef {
    std::string id;
    std::string script;
    int hp = 3;
    float radius = 0.38f;
    bool isBoss = false;
    int spriteRow = 2;
    EnemySpriteStyle spriteStyle = EnemySpriteStyle::Generic;
};

struct EncounterEntry {
    std::string tier;
    int slots = 2;
    std::vector<std::vector<std::string>> variants;
};

struct RelicDef {
    std::string id;
    RelicId relicId = RelicId::None;
    std::string name;
    int atlasCol = 0;
    int maxHpBonus = 0;
    int healOnPickup = 0;
    int attackDamageBonus = 0;
    float speedScale = 1.0f;
    int parryWindowBonusTicks = 0;
    int guardStaminaBonus = 0;
    std::string script;
};

struct GameData {
    std::vector<EnemyDef> enemies;
    std::vector<EncounterEntry> encounters;
    std::vector<RelicDef> relics;

    static GameData BuiltinDefaults();

    bool LoadDirectory(const std::filesystem::path& dir, std::string& error);
    bool LoadUnits(std::span<const GameDataUnit> units, std::string& error);

    const EnemyDef* FindEnemy(std::string_view id) const;
    const RelicDef* FindRelic(RelicId id) const;
    const RelicDef* FindRelicById(std::string_view id) const;
    std::vector<std::string> PickEncounter(std::string_view tier, size_t slotCount, uint64_t variantSeed) const;
};

}  // namespace game
