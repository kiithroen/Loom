#include "GameData.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace game {
namespace {

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : src_(input) {}

    void SkipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                pos_++;
            } else {
                break;
            }
        }
    }

    bool AtEnd() {
        SkipWs();
        return pos_ >= src_.size();
    }

    char Peek() {
        SkipWs();
        return pos_ < src_.size() ? src_[pos_] : '\0';
    }

    bool Consume(char expected, std::string& error) {
        SkipWs();
        if (pos_ >= src_.size() || src_[pos_] != expected) {
            error = "JSON 구문 오류: '" + std::string(1, expected) + "' 가 필요하다 (위치 " + std::to_string(pos_) + ")";
            return false;
        }
        pos_++;
        return true;
    }

    bool ParseString(std::string& out, std::string& error) {
        SkipWs();
        if (pos_ >= src_.size() || src_[pos_] != '"') {
            error = "JSON 문자열이 필요하다 (위치 " + std::to_string(pos_) + ")";
            return false;
        }
        pos_++;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    error = "JSON 문자열 이스케이프가 끝나지 않았다";
                    return false;
                }
                char esc = src_[pos_++];
                switch (esc) {
                    case '"':
                        out.push_back('"');
                        break;
                    case '\\':
                        out.push_back('\\');
                        break;
                    case '/':
                        out.push_back('/');
                        break;
                    case 'b':
                        out.push_back('\b');
                        break;
                    case 'f':
                        out.push_back('\f');
                        break;
                    case 'n':
                        out.push_back('\n');
                        break;
                    case 'r':
                        out.push_back('\r');
                        break;
                    case 't':
                        out.push_back('\t');
                        break;
                    default:
                        error = "알 수 없는 JSON 이스케이프: \\" + std::string(1, esc);
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        error = "JSON 문자열이 닫히지 않았다";
        return false;
    }

    bool ParseInt(int& out, std::string& error) {
        SkipWs();
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            pos_++;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            error = "JSON 정수가 필요하다 (위치 " + std::to_string(start) + ")";
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            pos_++;
        }
        std::string numStr(src_.substr(start, pos_ - start));
        char* endPtr = nullptr;
        long val = std::strtol(numStr.c_str(), &endPtr, 10);
        if (endPtr != numStr.c_str() + numStr.size()) {
            error = "JSON 정수 파싱 실패 (위치 " + std::to_string(start) + ")";
            return false;
        }
        out = static_cast<int>(val);
        return true;
    }

    bool ParseFloat(float& out, std::string& error) {
        SkipWs();
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            pos_++;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            error = "JSON 숫자가 필요하다 (위치 " + std::to_string(start) + ")";
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            pos_++;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            pos_++;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                error = "JSON 소수점 뒤 숫자가 필요하다 (위치 " + std::to_string(start) + ")";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                pos_++;
            }
        }
        std::string numStr(src_.substr(start, pos_ - start));
        char* endPtr = nullptr;
        float val = std::strtof(numStr.c_str(), &endPtr);
        if (endPtr != numStr.c_str() + numStr.size() || !std::isfinite(val)) {
            error = "JSON 실수 파싱 실패 (위치 " + std::to_string(start) + ")";
            return false;
        }
        out = val;
        return true;
    }

    bool ParseBool(bool& out, std::string& error) {
        SkipWs();
        if (src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = true;
            return true;
        }
        if (src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = false;
            return true;
        }
        error = "JSON 불리언이 필요하다 (위치 " + std::to_string(pos_) + ")";
        return false;
    }

    bool SkipValue(std::string& error) {
        char c = Peek();
        if (c == '"') {
            std::string dummy;
            return ParseString(dummy, error);
        }
        if (c == '{') {
            if (!Consume('{', error)) return false;
            if (Peek() == '}') return Consume('}', error);
            while (true) {
                std::string key;
                if (!ParseString(key, error) || !Consume(':', error) || !SkipValue(error)) return false;
                if (Peek() == ',') {
                    pos_++;
                    continue;
                }
                return Consume('}', error);
            }
        }
        if (c == '[') {
            if (!Consume('[', error)) return false;
            if (Peek() == ']') return Consume(']', error);
            while (true) {
                if (!SkipValue(error)) return false;
                if (Peek() == ',') {
                    pos_++;
                    continue;
                }
                return Consume(']', error);
            }
        }
        if (c == 't' || c == 'f') {
            bool b = false;
            return ParseBool(b, error);
        }
        if (src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            return true;
        }
        float f = 0.0f;
        return ParseFloat(f, error);
    }

private:
    std::string_view src_;
    size_t pos_ = 0;
};

bool ParseSpriteStyle(std::string_view s, EnemySpriteStyle& out) {
    if (s == "generic") {
        out = EnemySpriteStyle::Generic;
        return true;
    }
    if (s == "slime") {
        out = EnemySpriteStyle::Slime;
        return true;
    }
    if (s == "archer") {
        out = EnemySpriteStyle::Archer;
        return true;
    }
    if (s == "knight") {
        out = EnemySpriteStyle::Knight;
        return true;
    }
    if (s == "boss") {
        out = EnemySpriteStyle::Boss;
        return true;
    }
    return false;
}

RelicId RelicIdFromString(std::string_view id) {
    if (id == "HeartVessel") return RelicId::HeartVessel;
    if (id == "KeenEdge") return RelicId::KeenEdge;
    if (id == "SwiftBoots") return RelicId::SwiftBoots;
    if (id == "AegisCrest") return RelicId::AegisCrest;
    if (id == "VampiricFang") return RelicId::VampiricFang;
    if (id == "PrismShield") return RelicId::PrismShield;
    if (id == "ShockBuckler") return RelicId::ShockBuckler;
    if (id == "IronBoots") return RelicId::IronBoots;
    if (id == "ShadowCloak") return RelicId::ShadowCloak;
    if (id == "CrushingGauntlet") return RelicId::CrushingGauntlet;
    return RelicId::None;
}

bool ParseEnemiesJson(std::string_view json, std::vector<EnemyDef>& out, std::string& error) {
    JsonParser p(json);
    if (!p.Consume('[', error)) return false;
    std::vector<EnemyDef> parsed;
    std::unordered_set<std::string> seenIds;

    if (p.Peek() != ']') {
        while (true) {
            if (!p.Consume('{', error)) return false;
            EnemyDef def;
            bool hasId = false;
            bool hasScript = false;
            if (p.Peek() != '}') {
                while (true) {
                    std::string key;
                    if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                    if (key == "id") {
                        if (!p.ParseString(def.id, error)) return false;
                        hasId = !def.id.empty();
                    } else if (key == "script") {
                        if (!p.ParseString(def.script, error)) return false;
                        hasScript = !def.script.empty();
                    } else if (key == "hp") {
                        if (!p.ParseInt(def.hp, error)) return false;
                    } else if (key == "radius") {
                        if (!p.ParseFloat(def.radius, error)) return false;
                    } else if (key == "isBoss") {
                        if (!p.ParseBool(def.isBoss, error)) return false;
                    } else if (key == "spriteRow") {
                        if (!p.ParseInt(def.spriteRow, error)) return false;
                    } else if (key == "spriteStyle") {
                        std::string styleStr;
                        if (!p.ParseString(styleStr, error)) return false;
                        if (!ParseSpriteStyle(styleStr, def.spriteStyle)) {
                            error = "enemies.json: 알 수 없는 spriteStyle: " + styleStr;
                            return false;
                        }
                    } else {
                        if (!p.SkipValue(error)) return false;
                    }
                    if (p.Peek() == ',') {
                        std::string dummy;
                        p.Consume(',', dummy);
                        continue;
                    }
                    break;
                }
            }
            if (!p.Consume('}', error)) return false;
            if (!hasId || !hasScript) {
                error = "enemies.json: id 와 script 는 필수다";
                return false;
            }
            if (def.hp <= 0 || def.radius <= 0.0f) {
                error = "enemies.json: hp 와 radius 는 양수여야 한다 (" + def.id + ")";
                return false;
            }
            if (!seenIds.insert(def.id).second) {
                error = "enemies.json: 중복된 적 id: " + def.id;
                return false;
            }
            parsed.push_back(std::move(def));
            if (p.Peek() == ',') {
                std::string dummy;
                p.Consume(',', dummy);
                continue;
            }
            break;
        }
    }
    if (!p.Consume(']', error)) return false;
    if (!p.AtEnd()) {
        error = "enemies.json: 배열 뒤에 불필요한 문자가 있다";
        return false;
    }
    out = std::move(parsed);
    return true;
}

bool ParseEncountersJson(std::string_view json, std::vector<EncounterEntry>& out, std::string& error) {
    JsonParser p(json);
    if (!p.Consume('[', error)) return false;
    std::vector<EncounterEntry> parsed;

    if (p.Peek() != ']') {
        while (true) {
            if (!p.Consume('{', error)) return false;
            EncounterEntry entry;
            bool hasTier = false;
            if (p.Peek() != '}') {
                while (true) {
                    std::string key;
                    if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                    if (key == "tier") {
                        if (!p.ParseString(entry.tier, error)) return false;
                        hasTier = !entry.tier.empty();
                    } else if (key == "slots") {
                        if (!p.ParseInt(entry.slots, error)) return false;
                    } else if (key == "variants") {
                        if (!p.Consume('[', error)) return false;
                        if (p.Peek() != ']') {
                            while (true) {
                                if (!p.Consume('[', error)) return false;
                                std::vector<std::string> group;
                                if (p.Peek() != ']') {
                                    while (true) {
                                        std::string enemyId;
                                        if (!p.ParseString(enemyId, error)) return false;
                                        group.push_back(std::move(enemyId));
                                        if (p.Peek() == ',') {
                                            std::string dummy;
                                            p.Consume(',', dummy);
                                            continue;
                                        }
                                        break;
                                    }
                                }
                                if (!p.Consume(']', error)) return false;
                                if (group.empty()) {
                                    error = "encounters.json: 빈 variant 배열은 허용되지 않는다";
                                    return false;
                                }
                                entry.variants.push_back(std::move(group));
                                if (p.Peek() == ',') {
                                    std::string dummy;
                                    p.Consume(',', dummy);
                                    continue;
                                }
                                break;
                            }
                        }
                        if (!p.Consume(']', error)) return false;
                    } else {
                        if (!p.SkipValue(error)) return false;
                    }
                    if (p.Peek() == ',') {
                        std::string dummy;
                        p.Consume(',', dummy);
                        continue;
                    }
                    break;
                }
            }
            if (!p.Consume('}', error)) return false;
            if (!hasTier || entry.slots <= 0 || entry.variants.empty()) {
                error = "encounters.json: tier, 양수 slots, 비어 있지 않은 variants 가 필요하다";
                return false;
            }
            parsed.push_back(std::move(entry));
            if (p.Peek() == ',') {
                std::string dummy;
                p.Consume(',', dummy);
                continue;
            }
            break;
        }
    }
    if (!p.Consume(']', error)) return false;
    if (!p.AtEnd()) {
        error = "encounters.json: 배열 뒤에 불필요한 문자가 있다";
        return false;
    }
    out = std::move(parsed);
    return true;
}

bool ParseRelicsJson(std::string_view json, std::vector<RelicDef>& out, std::string& error) {
    JsonParser p(json);
    if (!p.Consume('[', error)) return false;
    std::vector<RelicDef> parsed;
    std::unordered_set<std::string> seenIds;

    if (p.Peek() != ']') {
        while (true) {
            if (!p.Consume('{', error)) return false;
            RelicDef def;
            bool hasId = false;
            bool hasName = false;
            if (p.Peek() != '}') {
                while (true) {
                    std::string key;
                    if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                    if (key == "id") {
                        if (!p.ParseString(def.id, error)) return false;
                        hasId = !def.id.empty();
                    } else if (key == "name") {
                        if (!p.ParseString(def.name, error)) return false;
                        hasName = !def.name.empty();
                    } else if (key == "atlasCol") {
                        if (!p.ParseInt(def.atlasCol, error)) return false;
                    } else if (key == "maxHpBonus") {
                        if (!p.ParseInt(def.maxHpBonus, error)) return false;
                    } else if (key == "healOnPickup") {
                        if (!p.ParseInt(def.healOnPickup, error)) return false;
                    } else if (key == "attackDamageBonus") {
                        if (!p.ParseInt(def.attackDamageBonus, error)) return false;
                    } else if (key == "speedScale") {
                        if (!p.ParseFloat(def.speedScale, error)) return false;
                    } else if (key == "parryWindowBonusTicks") {
                        if (!p.ParseInt(def.parryWindowBonusTicks, error)) return false;
                    } else if (key == "guardStaminaBonus") {
                        if (!p.ParseInt(def.guardStaminaBonus, error)) return false;
                    } else if (key == "script") {
                        if (!p.ParseString(def.script, error)) return false;
                    } else {
                        if (!p.SkipValue(error)) return false;
                    }
                    if (p.Peek() == ',') {
                        std::string dummy;
                        p.Consume(',', dummy);
                        continue;
                    }
                    break;
                }
            }
            if (!p.Consume('}', error)) return false;
            if (!hasId || !hasName) {
                error = "relics.json: id 와 name 은 필수다";
                return false;
            }
            if (def.speedScale <= 0.0f) {
                error = "relics.json: speedScale 은 양수여야 한다 (" + def.id + ")";
                return false;
            }
            if (!seenIds.insert(def.id).second) {
                error = "relics.json: 중복된 유물 id: " + def.id;
                return false;
            }
            def.relicId = RelicIdFromString(def.id);
            parsed.push_back(std::move(def));
            if (p.Peek() == ',') {
                std::string dummy;
                p.Consume(',', dummy);
                continue;
            }
            break;
        }
    }
    if (!p.Consume(']', error)) return false;
    if (!p.AtEnd()) {
        error = "relics.json: 배열 뒤에 불필요한 문자가 있다";
        return false;
    }
    out = std::move(parsed);
    return true;
}

}  // namespace

GameData GameData::BuiltinDefaults() {
    GameData d;
    d.enemies = {
        {"Slime", "Slime", 3, 0.34f, false, 2, EnemySpriteStyle::Slime},
        {"SkeletonArcher", "SkeletonArcher", 3, 0.35f, false, 3, EnemySpriteStyle::Archer},
        {"SkeletonKnight", "SkeletonKnight", 5, 0.42f, false, 4, EnemySpriteStyle::Knight},
        {"CryptGuardian", "CryptGuardian", 16, 0.58f, true, 5, EnemySpriteStyle::Boss},
        {"Generic", "Enemy", 3, 0.38f, false, 2, EnemySpriteStyle::Generic},
    };
    d.encounters = {
        {"early", 2, {{"Slime", "Slime"}, {"Slime", "SkeletonArcher"}}},
        {"early", 3, {{"Slime", "Slime", "SkeletonArcher"}}},
        {"mid", 2, {{"SkeletonKnight", "SkeletonArcher"}, {"Slime", "SkeletonKnight"}}},
        {"mid", 3, {{"Slime", "SkeletonArcher", "SkeletonKnight"}, {"Slime", "Slime", "SkeletonKnight"}}},
        {"deep", 2, {{"SkeletonKnight", "SkeletonArcher"}, {"SkeletonKnight", "SkeletonKnight"}}},
        {"deep", 3, {{"SkeletonKnight", "SkeletonArcher", "SkeletonArcher"}, {"SkeletonKnight", "SkeletonKnight", "SkeletonArcher"}}},
    };
    d.relics = {
        {"HeartVessel", RelicId::HeartVessel, "Heart Vessel", 0, 1, 1, 0, 1.0f, 0, 0, ""},
        {"KeenEdge", RelicId::KeenEdge, "Keen Edge", 1, 0, 0, 1, 1.0f, 0, 0, ""},
        {"SwiftBoots", RelicId::SwiftBoots, "Swift Boots", 2, 0, 0, 0, 1.15f, 0, 0, ""},
        {"AegisCrest", RelicId::AegisCrest, "Aegis Crest", 3, 0, 0, 0, 1.0f, 3, 1, ""},
        {"VampiricFang", RelicId::VampiricFang, "Vampiric Fang", 4, 0, 0, 0, 1.0f, 0, 0, ""},
        {"PrismShield", RelicId::PrismShield, "Prism Shield", 10, 0, 0, 0, 1.0f, 0, 0, ""},
        {"ShockBuckler", RelicId::ShockBuckler, "Shock Buckler", 11, 0, 0, 0, 1.0f, 0, 0, ""},
        {"IronBoots", RelicId::IronBoots, "Iron Boots", 12, 0, 0, 0, 1.0f, 0, 0, ""},
        {"ShadowCloak", RelicId::ShadowCloak, "Shadow Cloak", 13, 0, 0, 0, 1.0f, 0, 0, ""},
        {"CrushingGauntlet", RelicId::CrushingGauntlet, "Crushing Gauntlet", 14, 0, 0, 0, 1.0f, 0, 0, ""},
    };
    return d;
}

bool GameData::LoadDirectory(const std::filesystem::path& dir, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        error = "데이터 디렉터리를 열 수 없다: " + dir.string();
        return false;
    }
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            paths.push_back(entry.path());
        }
    }
    if (ec) {
        error = "데이터 디렉터리 순회 실패: " + dir.string();
        return false;
    }
    std::sort(paths.begin(), paths.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return a.filename().string() < b.filename().string();
    });
    if (paths.empty()) {
        error = "데이터 파일이 없다: " + dir.string();
        return false;
    }

    std::vector<GameDataUnit> units;
    units.reserve(paths.size());
    for (const auto& p : paths) {
        std::ifstream in(p, std::ios::binary);
        if (!in) {
            error = "데이터 파일을 열 수 없다: " + p.string();
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        units.push_back({p.filename().string(), ss.str()});
    }
    return LoadUnits(units, error);
}

bool GameData::LoadUnits(std::span<const GameDataUnit> units, std::string& error) {
    for (const GameDataUnit& u : units) {
        if (u.name == "enemies.json") {
            if (!ParseEnemiesJson(u.content, enemies, error)) {
                return false;
            }
        } else if (u.name == "encounters.json") {
            if (!ParseEncountersJson(u.content, encounters, error)) {
                return false;
            }
        } else if (u.name == "relics.json") {
            if (!ParseRelicsJson(u.content, relics, error)) {
                return false;
            }
        }
    }
    return true;
}

const EnemyDef* GameData::FindEnemy(std::string_view id) const {
    for (const EnemyDef& e : enemies) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

const RelicDef* GameData::FindRelic(RelicId id) const {
    for (const RelicDef& r : relics) {
        if (r.relicId == id) {
            return &r;
        }
    }
    return nullptr;
}

const RelicDef* GameData::FindRelicById(std::string_view id) const {
    for (const RelicDef& r : relics) {
        if (r.id == id) {
            return &r;
        }
    }
    return nullptr;
}

std::vector<std::string> GameData::PickEncounter(std::string_view tier, size_t slotCount, uint64_t variantSeed) const {
    int targetSlots = slotCount <= 2 ? 2 : 3;
    for (const EncounterEntry& e : encounters) {
        if (e.tier == tier && e.slots == targetSlots && !e.variants.empty()) {
            const auto& chosen = e.variants[static_cast<size_t>(variantSeed % e.variants.size())];
            std::vector<std::string> result;
            result.reserve(slotCount);
            for (size_t i = 0; i < slotCount; ++i) {
                result.push_back(chosen[std::min(i, chosen.size() - 1)]);
            }
            return result;
        }
    }
    return std::vector<std::string>(slotCount, "Slime");
}

}  // namespace game
