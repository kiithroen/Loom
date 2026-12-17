#include "GameData.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_set>

#include "Loom/Json.h"
#include "Loom/RuntimeTools.h"

namespace game {
namespace {

using loom::JsonReader;
using loom::JsonValue;

// json 을 DOM 으로 읽고 최상위가 배열(wantArray)이나 객체인지 본다. 실패하면 error 에 "파일: 까닭"을 넣는다
bool ReadRoot(std::string_view json, std::string_view file, bool wantArray, JsonValue& root, std::string& error) {
    std::string parseError;
    if (!loom::ParseJson(json, root, parseError)) {
        error = std::string(file) + ": " + parseError;
        return false;
    }
    if (wantArray ? !root.IsArray() : !root.IsObject()) {
        error = std::string(file) + (wantArray ? ": 최상위가 배열이 아니다" : ": 최상위가 객체가 아니다");
        return false;
    }
    return true;
}

// 리더 오류를 "파일: 경로: 까닭"으로 error 에 옮기고 false 를 돌려준다
bool FailWith(const JsonReader& r, std::string_view file, std::string& error) {
    error = std::string(file) + ": " + r.Error();
    return false;
}

// JSON 문자열 값 표기(snake_case)를 스프라이트 스타일 enum 으로 바꾼다. 모르는 이름이면 false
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
    if (s == "bog_toad") {
        out = EnemySpriteStyle::BogToad;
        return true;
    }
    if (s == "spore_mage") {
        out = EnemySpriteStyle::SporeMage;
        return true;
    }
    if (s == "cinder_imp") {
        out = EnemySpriteStyle::CinderImp;
        return true;
    }
    if (s == "abyssal_warden") {
        out = EnemySpriteStyle::AbyssalWarden;
        return true;
    }
    if (s == "mire_hydra") {
        out = EnemySpriteStyle::MireHydra;
        return true;
    }
    if (s == "abyssal_lord") {
        out = EnemySpriteStyle::AbyssalLord;
        return true;
    }
    return false;
}

// enemies.json 의 fields(필드 이름 → 값)를 읽는다. 값을 쓴 모양이 덮어쓸 타입이다: 불리언, 정수 리터럴(Int), 그 밖의 숫자(Float)
bool ReadFieldOverrides(JsonReader& r, const JsonValue& fields, std::string_view path,
                        std::vector<EnemyFieldOverride>& out) {
    for (const JsonValue::Member& m : fields.Members()) {
        EnemyFieldOverride ov;
        ov.name = m.first;
        const JsonValue& v = m.second;
        if (v.IsBool()) {
            ov.kind = EnemyFieldOverride::Kind::Bool;
            ov.boolValue = v.AsBool();
        } else if (v.GetInt64(ov.intValue)) {
            ov.kind = EnemyFieldOverride::Kind::Int;
        } else if (v.IsNumber()) {
            ov.kind = EnemyFieldOverride::Kind::Float;
            ov.floatValue = v.AsNumber();
        } else {
            return r.Fail(JsonReader::Child(path, m.first), "불리언이나 숫자가 아니다");
        }
        out.push_back(std::move(ov));
    }
    return true;
}

// Parse*Json 은 모두 같은 규칙이다. 파일 전체를 DOM 으로 읽고 검증해 임시 값에 담은 뒤 성공했을 때만 out 을 바꾼다
// (실패하면 기존 데이터를 그대로 둔다). 모르는 키는 건너뛰고 빠진 키는 정의 구조체의 기본값을 쓴다. 정수 필드는 정수 리터럴만,
// 실수 필드는 모든 숫자를 받는다. 종류 오류는 "파일: [항목 번호]: 까닭" 꼴이다. 아래부터 적 정의 파서다
bool ParseEnemiesJson(std::string_view json, std::vector<EnemyDef>& out, std::string& error) {
    constexpr std::string_view kFile = "enemies.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, true, root, error)) {
        return false;
    }
    JsonReader r;
    std::vector<EnemyDef> parsed;
    std::unordered_set<std::string> seenIds;
    for (size_t i = 0; i < root.Items().size(); ++i) {
        const JsonValue& item = root.Items()[i];
        const std::string at = JsonReader::Index("", i);
        EnemyDef def;
        std::string style;
        const JsonValue* fields = nullptr;
        if (!r.ExpectObject(item, at) || !r.OptionalString(item, "id", at, def.id) ||
            !r.OptionalString(item, "script", at, def.script) || !r.OptionalInt(item, "hp", at, def.hp) ||
            !r.OptionalFloat(item, "speed", at, def.speed) || !r.OptionalInt(item, "damage", at, def.damage) ||
            !r.OptionalInt(item, "parryStunTicks", at, def.parryStunTicks) ||
            !r.OptionalFloat(item, "radius", at, def.radius) || !r.OptionalBool(item, "isBoss", at, def.isBoss) ||
            !r.OptionalBool(item, "ignoresWater", at, def.ignoresWater) ||
            !r.OptionalBool(item, "ignoresLava", at, def.ignoresLava) ||
            !r.OptionalInt(item, "spriteRow", at, def.spriteRow) || !r.OptionalString(item, "spriteStyle", at, style) ||
            !r.OptionalObject(item, "fields", at, fields) ||
            (fields != nullptr && !ReadFieldOverrides(r, *fields, JsonReader::Child(at, "fields"), def.fields))) {
            return FailWith(r, kFile, error);
        }
        if (item.Find("spriteStyle") != nullptr && !ParseSpriteStyle(style, def.spriteStyle)) {
            error = "enemies.json: 알 수 없는 spriteStyle: " + style;
            return false;
        }
        if (def.id.empty() || def.script.empty()) {
            error = "enemies.json: id 와 script 는 필수다";
            return false;
        }
        if (def.hp <= 0 || def.radius <= 0.0f) {
            error = "enemies.json: hp 와 radius 는 양수여야 한다 (" + def.id + ")";
            return false;
        }
        // 0 은 "combat.json 값을 쓴다" 는 뜻이라 적은 값은 양수여야 한다
        if (item.Find("parryStunTicks") != nullptr && def.parryStunTicks <= 0) {
            error = "enemies.json: parryStunTicks 는 양수여야 한다 (" + def.id + ")";
            return false;
        }
        if (!seenIds.insert(def.id).second) {
            error = "enemies.json: 중복된 적 id: " + def.id;
            return false;
        }
        parsed.push_back(std::move(def));
    }
    out = std::move(parsed);
    return true;
}

bool ParseEncountersJson(std::string_view json, std::vector<EncounterEntry>& out, std::string& error) {
    constexpr std::string_view kFile = "encounters.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, true, root, error)) {
        return false;
    }
    JsonReader r;
    std::vector<EncounterEntry> parsed;
    for (size_t i = 0; i < root.Items().size(); ++i) {
        const JsonValue& item = root.Items()[i];
        const std::string at = JsonReader::Index("", i);
        EncounterEntry entry;
        const JsonValue* variants = nullptr;
        if (!r.ExpectObject(item, at) || !r.OptionalInt(item, "floor", at, entry.floor) ||
            !r.OptionalString(item, "tier", at, entry.tier) || !r.OptionalInt(item, "slots", at, entry.slots) ||
            !r.OptionalArray(item, "variants", at, variants)) {
            return FailWith(r, kFile, error);
        }
        for (size_t v = 0; variants != nullptr && v < variants->Items().size(); ++v) {
            const JsonValue& group = variants->Items()[v];
            const std::string groupAt = JsonReader::Index(JsonReader::Child(at, "variants"), v);
            if (!r.ExpectArray(group, groupAt)) {
                return FailWith(r, kFile, error);
            }
            if (group.Items().empty()) {
                error = "encounters.json: 빈 variant 배열은 허용되지 않는다";
                return false;
            }
            std::vector<std::string> enemyIds;
            for (size_t e = 0; e < group.Items().size(); ++e) {
                std::string enemyId;
                if (!r.GetString(group.Items()[e], JsonReader::Index(groupAt, e), enemyId)) {
                    return FailWith(r, kFile, error);
                }
                enemyIds.push_back(std::move(enemyId));
            }
            entry.variants.push_back(std::move(enemyIds));
        }
        if (entry.tier.empty() || entry.slots <= 0 || entry.variants.empty()) {
            error = "encounters.json: tier, 양수 slots, 비어 있지 않은 variants 가 필요하다";
            return false;
        }
        parsed.push_back(std::move(entry));
    }
    out = std::move(parsed);
    return true;
}

bool ParseRelicsJson(std::string_view json, std::vector<RelicDef>& out, std::string& error) {
    constexpr std::string_view kFile = "relics.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, true, root, error)) {
        return false;
    }
    JsonReader r;
    std::vector<RelicDef> parsed;
    std::unordered_set<std::string> seenIds;
    for (size_t i = 0; i < root.Items().size(); ++i) {
        const JsonValue& item = root.Items()[i];
        const std::string at = JsonReader::Index("", i);
        RelicDef def;
        if (!r.ExpectObject(item, at) || !r.OptionalString(item, "id", at, def.id) ||
            !r.OptionalString(item, "name", at, def.name) || !r.OptionalString(item, "color", at, def.color) ||
            !r.OptionalInt(item, "atlasCol", at, def.atlasCol) || !r.OptionalInt(item, "maxHpBonus", at, def.maxHpBonus) ||
            !r.OptionalInt(item, "healOnPickup", at, def.healOnPickup) ||
            !r.OptionalInt(item, "attackDamageBonus", at, def.attackDamageBonus) ||
            !r.OptionalFloat(item, "speedScale", at, def.speedScale) ||
            !r.OptionalInt(item, "parryWindowBonusTicks", at, def.parryWindowBonusTicks) ||
            !r.OptionalInt(item, "guardStaminaBonus", at, def.guardStaminaBonus) ||
            !r.OptionalString(item, "script", at, def.script)) {
            return FailWith(r, kFile, error);
        }
        if (def.id.empty() || def.name.empty()) {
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
        parsed.push_back(std::move(def));
    }
    out = std::move(parsed);
    return true;
}

// skills.json·weapons.json 처럼 id, name, script, cooldownTicks 를 공유하는 배열을 읽는다. fileName 은 오류 문구 앞에 붙는다.
// extra(reader, item, path, def) 는 그 파일만의 키를 읽고 실패하면 false(오류는 reader 에)를 돌려주며, validate(def, error) 는
// 항목 하나를 다 읽은 뒤 그 파일만의 범위를 확인한다
template <class Def, class Extra, class Validate>
bool ParseScriptDefsJson(std::string_view json, std::vector<Def>& out, std::string& error, std::string_view fileName,
                         Extra extra, Validate validate) {
    const std::string prefix = std::string(fileName) + ": ";
    JsonValue root;
    if (!ReadRoot(json, fileName, true, root, error)) {
        return false;
    }
    JsonReader r;
    std::vector<Def> parsed;
    std::unordered_set<std::string> seenIds;
    for (size_t i = 0; i < root.Items().size(); ++i) {
        const JsonValue& item = root.Items()[i];
        const std::string at = JsonReader::Index("", i);
        Def def;
        if (!r.ExpectObject(item, at) || !r.OptionalString(item, "id", at, def.id) ||
            !r.OptionalString(item, "name", at, def.name) || !r.OptionalString(item, "script", at, def.script) ||
            !r.OptionalInt(item, "cooldownTicks", at, def.cooldownTicks) || !extra(r, item, at, def)) {
            return FailWith(r, fileName, error);
        }
        if (def.id.empty() || def.name.empty() || def.script.empty()) {
            error = prefix + "id, name, script 는 필수다";
            return false;
        }
        if (def.cooldownTicks < 0) {
            error = prefix + "cooldownTicks 는 0 이상이어야 한다 (" + def.id + ")";
            return false;
        }
        if (!validate(def, error)) {
            return false;
        }
        if (!seenIds.insert(def.id).second) {
            error = prefix + "중복된 id: " + def.id;
            return false;
        }
        parsed.push_back(std::move(def));
    }
    out = std::move(parsed);
    return true;
}

// skills.json: 공통 키에 atlasCol(0~15, 필수)을 더 읽는다
bool ParseSkillsJson(std::string_view json, std::vector<SkillDef>& out, std::string& error) {
    return ParseScriptDefsJson(
        json, out, error, "skills.json",
        [](JsonReader& r, const JsonValue& item, const std::string& at, SkillDef& def) {
            return r.OptionalInt(item, "atlasCol", at, def.atlasCol);
        },
        [](const SkillDef& def, std::string& err) {
            if (def.atlasCol < 0 || def.atlasCol > 15) {
                err = "skills.json: atlasCol 은 0~15 여야 한다 (" + def.id + ")";
                return false;
            }
            return true;
        });
}

// weapons.json: 공통 키에 atlasCol(0~15)과 parryWindowBonusTicks(0 이상)를 더 읽는다
bool ParseWeaponsJson(std::string_view json, std::vector<WeaponDef>& out, std::string& error) {
    return ParseScriptDefsJson(
        json, out, error, "weapons.json",
        [](JsonReader& r, const JsonValue& item, const std::string& at, WeaponDef& def) {
            return r.OptionalInt(item, "atlasCol", at, def.atlasCol) &&
                   r.OptionalInt(item, "parryWindowBonusTicks", at, def.parryWindowBonusTicks);
        },
        [](const WeaponDef& def, std::string& err) {
            if (def.atlasCol < 0 || def.atlasCol > 15) {
                err = "weapons.json: atlasCol 은 0~15 여야 한다 (" + def.id + ")";
                return false;
            }
            if (def.parryWindowBonusTicks < 0) {
                err = "weapons.json: parryWindowBonusTicks 는 0 이상이어야 한다 (" + def.id + ")";
                return false;
            }
            return true;
        });
}

// shop.json: { "relicPrice": n, "floorPriceStep": f,
//              "items": [ { id, name, shelf, price, heal, maxHp, guardStamina, shield, rollCooldownScale, atlasCol }, ... ] }
bool ParseShopJson(std::string_view json, ShopConfig& out, std::string& error) {
    constexpr std::string_view kFile = "shop.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, false, root, error)) {
        return false;
    }
    JsonReader r;
    ShopConfig cfg;
    const JsonValue* items = nullptr;
    if (!r.OptionalInt(root, "relicPrice", "", cfg.relicPrice) ||
        !r.OptionalFloat(root, "floorPriceStep", "", cfg.floorPriceStep) || !r.OptionalArray(root, "items", "", items)) {
        return FailWith(r, kFile, error);
    }
    std::unordered_set<std::string> seenIds;
    for (size_t i = 0; items != nullptr && i < items->Items().size(); ++i) {
        const JsonValue& entry = items->Items()[i];
        const std::string at = JsonReader::Index("items", i);
        ShopItemDef item;
        if (!r.ExpectObject(entry, at) || !r.OptionalString(entry, "id", at, item.id) ||
            !r.OptionalString(entry, "name", at, item.name) || !r.OptionalInt(entry, "shelf", at, item.shelf) ||
            !r.OptionalInt(entry, "price", at, item.price) || !r.OptionalInt(entry, "heal", at, item.heal) ||
            !r.OptionalInt(entry, "maxHp", at, item.maxHp) || !r.OptionalInt(entry, "guardStamina", at, item.guardStamina) ||
            !r.OptionalInt(entry, "shield", at, item.shield) ||
            !r.OptionalFloat(entry, "rollCooldownScale", at, item.rollCooldownScale) ||
            !r.OptionalInt(entry, "atlasCol", at, item.atlasCol)) {
            return FailWith(r, kFile, error);
        }
        if (item.id.empty() || item.name.empty()) {
            error = "shop.json: 물건의 id 와 name 은 필수다";
            return false;
        }
        if (item.price <= 0 || item.shelf < 0) {
            error = "shop.json: price 는 양수, shelf 는 0 이상이어야 한다 (" + item.id + ")";
            return false;
        }
        if (item.shield < 0 || item.maxHp < 0 || item.heal < 0 || item.guardStamina < 0 ||
            item.rollCooldownScale <= 0.0f) {
            error = "shop.json: shield/maxHp/heal/guardStamina 는 0 이상, rollCooldownScale 은 양수여야 한다 (" +
                    item.id + ")";
            return false;
        }
        if (!seenIds.insert(item.id).second) {
            error = "shop.json: 중복된 물건 id: " + item.id;
            return false;
        }
        cfg.items.push_back(std::move(item));
    }
    if (cfg.relicPrice <= 0) {
        error = "shop.json: relicPrice 는 양수여야 한다";
        return false;
    }
    if (cfg.floorPriceStep < 0.0f) {
        error = "shop.json: floorPriceStep 은 0 이상이어야 한다";
        return false;
    }
    out = std::move(cfg);
    return true;
}

// unlocks.json: { "shardsPerRoom": n, "shardsPerBoss": n, "unlocks": [ { id, kind("relic"|"weapon"|"skill"), cost }, ... ] }.
// id 가 가리키는 정의가 있는지는 모든 파일을 읽은 뒤 LoadUnits 가 본다
bool ParseUnlocksJson(std::string_view json, MetaConfig& out, std::string& error) {
    constexpr std::string_view kFile = "unlocks.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, false, root, error)) {
        return false;
    }
    JsonReader r;
    MetaConfig cfg;
    const JsonValue* unlocks = nullptr;
    if (!r.OptionalInt(root, "shardsPerRoom", "", cfg.shardsPerRoom) ||
        !r.OptionalInt(root, "shardsPerBoss", "", cfg.shardsPerBoss) || !r.OptionalArray(root, "unlocks", "", unlocks)) {
        return FailWith(r, kFile, error);
    }
    std::unordered_set<std::string> seenIds;
    for (size_t i = 0; unlocks != nullptr && i < unlocks->Items().size(); ++i) {
        const JsonValue& entry = unlocks->Items()[i];
        const std::string at = JsonReader::Index("unlocks", i);
        UnlockDef def;
        std::string kind;
        if (!r.ExpectObject(entry, at) || !r.OptionalString(entry, "id", at, def.id) ||
            !r.OptionalString(entry, "kind", at, kind) || !r.OptionalInt(entry, "cost", at, def.cost)) {
            return FailWith(r, kFile, error);
        }
        if (def.id.empty()) {
            error = "unlocks.json: 해금의 id 는 필수다";
            return false;
        }
        if (kind == "relic") {
            def.kind = UnlockKind::Relic;
        } else if (kind == "weapon") {
            def.kind = UnlockKind::Weapon;
        } else if (kind == "skill") {
            def.kind = UnlockKind::Skill;
        } else {
            error = "unlocks.json: kind 는 relic·weapon·skill 중 하나여야 한다 (" + def.id + ")";
            return false;
        }
        if (def.cost <= 0) {
            error = "unlocks.json: cost 는 양수여야 한다 (" + def.id + ")";
            return false;
        }
        if (!seenIds.insert(def.id).second) {
            error = "unlocks.json: 중복된 해금 id: " + def.id;
            return false;
        }
        cfg.unlocks.push_back(std::move(def));
    }
    if (cfg.shardsPerRoom < 0 || cfg.shardsPerBoss < 0) {
        error = "unlocks.json: shardsPerRoom·shardsPerBoss 는 0 이상이어야 한다";
        return false;
    }
    out = std::move(cfg);
    return true;
}

// curse.json: { "hpCost": n, "gold": n, "relics": [ id, ... ] }. 유물이 정의에 있는지는 LoadUnits 가 모두 읽은 뒤 본다
bool ParseCurseJson(std::string_view json, CurseConfig& out, std::string& error) {
    constexpr std::string_view kFile = "curse.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, false, root, error)) {
        return false;
    }
    JsonReader r;
    CurseConfig cfg;
    const JsonValue* relics = nullptr;
    if (!r.OptionalInt(root, "hpCost", "", cfg.hpCost) || !r.OptionalInt(root, "gold", "", cfg.gold) ||
        !r.OptionalArray(root, "relics", "", relics)) {
        return FailWith(r, kFile, error);
    }
    for (size_t i = 0; relics != nullptr && i < relics->Items().size(); ++i) {
        std::string id;
        if (!r.GetString(relics->Items()[i], JsonReader::Index("relics", i), id)) {
            return FailWith(r, kFile, error);
        }
        if (id.empty() || std::find(cfg.relics.begin(), cfg.relics.end(), id) != cfg.relics.end()) {
            error = "curse.json: relics 에 빈 id 나 중복 id 가 있다: " + id;
            return false;
        }
        cfg.relics.push_back(std::move(id));
    }
    if (cfg.hpCost <= 0 || cfg.gold < 0) {
        error = "curse.json: hpCost 는 양수, gold 는 0 이상이어야 한다";
        return false;
    }
    out = std::move(cfg);
    return true;
}

// upgrades.json: [ { id, name, atlasCol, attackDamage, maxHp, heal, guardStamina, rollCooldownScale }, ... ]
bool ParseUpgradesJson(std::string_view json, std::vector<UpgradeDef>& out, std::string& error) {
    constexpr std::string_view kFile = "upgrades.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, true, root, error)) {
        return false;
    }
    JsonReader r;
    std::vector<UpgradeDef> parsed;
    std::unordered_set<std::string> seenIds;
    for (size_t i = 0; i < root.Items().size(); ++i) {
        const JsonValue& item = root.Items()[i];
        const std::string at = JsonReader::Index("", i);
        UpgradeDef def;
        if (!r.ExpectObject(item, at) || !r.OptionalString(item, "id", at, def.id) ||
            !r.OptionalString(item, "name", at, def.name) || !r.OptionalInt(item, "atlasCol", at, def.atlasCol) ||
            !r.OptionalInt(item, "attackDamage", at, def.attackDamage) || !r.OptionalInt(item, "maxHp", at, def.maxHp) ||
            !r.OptionalInt(item, "heal", at, def.heal) || !r.OptionalInt(item, "guardStamina", at, def.guardStamina) ||
            !r.OptionalFloat(item, "rollCooldownScale", at, def.rollCooldownScale)) {
            return FailWith(r, kFile, error);
        }
        if (def.id.empty() || def.name.empty()) {
            error = "upgrades.json: id 와 name 은 필수다";
            return false;
        }
        if (def.rollCooldownScale <= 0.0f || def.attackDamage < 0 || def.maxHp < 0 || def.heal < 0 ||
            def.guardStamina < 0) {
            error = "upgrades.json: 효과는 0 이상, rollCooldownScale 은 양수여야 한다 (" + def.id + ")";
            return false;
        }
        if (!seenIds.insert(def.id).second) {
            error = "upgrades.json: 중복된 강화 id: " + def.id;
            return false;
        }
        parsed.push_back(std::move(def));
    }
    out = std::move(parsed);
    return true;
}

// combat.json: 섹션(player·attack·charge·guard·roll·knockback·drops) 객체마다 수치를 읽는다. 빠진 섹션·키는 out 의 지금 값을 둔다
bool ParseCombatJson(std::string_view json, CombatConfig& out, std::string& error) {
    constexpr std::string_view kFile = "combat.json";
    JsonValue root;
    if (!ReadRoot(json, kFile, false, root, error)) {
        return false;
    }
    JsonReader r;
    CombatConfig cfg = out;
    // 섹션이 있으면 read(섹션 객체, 경로)로 읽는다
    auto section = [&](std::string_view name, auto&& read) -> bool {
        const JsonValue* s = nullptr;
        if (!r.OptionalObject(root, name, "", s)) {
            return false;
        }
        return s == nullptr || read(*s, name);
    };
    const bool ok =
        section("player",
                [&](const JsonValue& s, std::string_view at) {
                    return r.OptionalInt(s, "maxHp", at, cfg.playerMaxHp) &&
                           r.OptionalFloat(s, "speed", at, cfg.playerSpeed) &&
                           r.OptionalFloat(s, "radius", at, cfg.playerRadius) &&
                           r.OptionalInt(s, "attackDamage", at, cfg.playerAttackDamage) &&
                           r.OptionalFloat(s, "attackRange", at, cfg.playerAttackRange) &&
                           r.OptionalInt(s, "guardStamina", at, cfg.playerGuardStamina) &&
                           r.OptionalString(s, "defaultSkill", at, cfg.defaultSkill) &&
                           r.OptionalString(s, "defaultWeapon", at, cfg.defaultWeapon);
                }) &&
        section("attack",
                [&](const JsonValue& s, std::string_view at) {
                    return r.OptionalInt(s, "cooldownTicks", at, cfg.attackCooldownTicks) &&
                           r.OptionalInt(s, "visualTicks", at, cfg.attackVisualTicks) &&
                           r.OptionalInt(s, "sweepTicks", at, cfg.attackSweepTicks) &&
                           r.OptionalFloat(s, "arcCos", at, cfg.attackArcCos) &&
                           r.OptionalFloat(s, "beamSpeed", at, cfg.beamSpeed) &&
                           r.OptionalFloat(s, "beamMaxDistance", at, cfg.beamMaxDistance) &&
                           r.OptionalFloat(s, "beamRadius", at, cfg.beamRadius);
                }) &&
        section("charge",
                [&](const JsonValue& s, std::string_view at) {
                    return r.OptionalInt(s, "ticks", at, cfg.chargeTicks) &&
                           r.OptionalFloat(s, "moveSpeedScale", at, cfg.chargeMoveSpeedScale) &&
                           r.OptionalInt(s, "spinTicks", at, cfg.spinTicks) &&
                           r.OptionalFloat(s, "spinRadius", at, cfg.spinRadius) &&
                           r.OptionalInt(s, "spinDamageScale", at, cfg.spinDamageScale) &&
                           r.OptionalFloat(s, "spinKnockbackScale", at, cfg.spinKnockbackScale);
                }) &&
        section("guard",
                [&](const JsonValue& s, std::string_view at) {
                    return r.OptionalFloat(s, "moveSpeedScale", at, cfg.guardMoveSpeedScale) &&
                           r.OptionalFloat(s, "frontDotMin", at, cfg.shieldFrontDotMin) &&
                           r.OptionalInt(s, "baseParryWindowTicks", at, cfg.baseParryWindowTicks) &&
                           r.OptionalInt(s, "minParryWindowTicks", at, cfg.minParryWindowTicks) &&
                           r.OptionalInt(s, "parryDecayStepTicks", at, cfg.parryDecayStepTicks) &&
                           r.OptionalInt(s, "parryRecoveryTicks", at, cfg.parryRecoveryTicks) &&
                           r.OptionalInt(s, "staminaRegenDelayTicks", at, cfg.guardStaminaRegenDelayTicks) &&
                           r.OptionalInt(s, "breakStunTicks", at, cfg.guardBreakStunTicks) &&
                           r.OptionalInt(s, "breakDamage", at, cfg.guardBreakDamage) &&
                           r.OptionalInt(s, "parryCounterTicks", at, cfg.parryCounterTicks) &&
                           r.OptionalInt(s, "parryCounterDamageBonus", at, cfg.parryCounterDamageBonus) &&
                           r.OptionalFloat(s, "parryCounterBeamRangeScale", at, cfg.parryCounterBeamRangeScale);
                }) &&
        section("roll",
                [&](const JsonValue& s, std::string_view at) {
                    return r.OptionalInt(s, "durationTicks", at, cfg.rollDurationTicks) &&
                           r.OptionalInt(s, "iFrameTicks", at, cfg.rollIFrameTicks) &&
                           r.OptionalFloat(s, "speedScale", at, cfg.rollSpeedScale) &&
                           r.OptionalFloat(s, "recoverySpeedScale", at, cfg.rollRecoverySpeedScale) &&
                           r.OptionalInt(s, "cooldownTicks", at, cfg.rollCooldownTicks);
                }) &&
        section("knockback",
                [&](const JsonValue& s, std::string_view at) {
                    return r.OptionalInt(s, "ticks", at, cfg.knockbackTicks) &&
                           r.OptionalFloat(s, "decay", at, cfg.knockbackDecay) &&
                           r.OptionalFloat(s, "swordSpeed", at, cfg.swordKnockbackSpeed) &&
                           r.OptionalFloat(s, "guardSpeed", at, cfg.guardKnockbackSpeed) &&
                           r.OptionalFloat(s, "hurtSpeed", at, cfg.hurtKnockbackSpeed) &&
                           r.OptionalFloat(s, "parryEnemySpeed", at, cfg.parryEnemyKnockbackSpeed) &&
                           r.OptionalInt(s, "parryStunTicks", at, cfg.parryStunTicks) &&
                           r.OptionalInt(s, "pillarCrashStunTicks", at, cfg.pillarCrashStunTicks) &&
                           r.OptionalInt(s, "wallSlamStunTicks", at, cfg.wallSlamStunTicks) &&
                           r.OptionalFloat(s, "reflectedProjectileSpeedScale", at, cfg.reflectedProjectileSpeedScale) &&
                           r.OptionalInt(s, "reflectedProjectileDamageBonus", at, cfg.reflectedProjectileDamageBonus) &&
                           r.OptionalInt(s, "swordHitstopTicks", at, cfg.swordHitstopTicks) &&
                           r.OptionalInt(s, "parryHitstopTicks", at, cfg.parryHitstopTicks) &&
                           r.OptionalInt(s, "playerHurtHitstopTicks", at, cfg.playerHurtHitstopTicks);
                }) &&
        section("drops", [&](const JsonValue& s, std::string_view at) {
            return r.OptionalInt(s, "maxShield", at, cfg.maxShield) && r.OptionalInt(s, "orbAttackBonus", at, cfg.orbAttackBonus) &&
                   r.OptionalFloat(s, "orbSpeedScale", at, cfg.orbSpeedScale);
        });
    if (!ok) {
        return FailWith(r, kFile, error);
    }
    if (cfg.playerMaxHp <= 0 || cfg.playerSpeed <= 0.0f || cfg.playerRadius <= 0.0f ||
        cfg.playerAttackDamage <= 0 || cfg.playerAttackRange <= 0.0f || cfg.rollDurationTicks <= 0) {
        error = "combat.json: 기본 플레이어/구르기 수치는 양수여야 한다";
        return false;
    }
    if (cfg.parryStunTicks < 0 || cfg.pillarCrashStunTicks < 0 || cfg.wallSlamStunTicks < 0) {
        error = "combat.json: knockback 의 parryStunTicks·pillarCrashStunTicks·wallSlamStunTicks 는 0 이상이어야 한다";
        return false;
    }
    if (cfg.maxShield < 0 || cfg.orbAttackBonus < 0 || cfg.orbSpeedScale <= 0.0f) {
        error = "combat.json: drops 의 maxShield·orbAttackBonus 는 0 이상, orbSpeedScale 은 양수여야 한다";
        return false;
    }
    out = std::move(cfg);
    return true;
}

}  // namespace

GameData GameData::BuiltinDefaults() {
    GameData d;
    d.enemies = {
        {"Slime", "Slime", 3, 32.0f, 1, 5.44f, false, false, false, 2, EnemySpriteStyle::Slime, {}, 54},
        {"ElderSlime",
         "Slime",
         6,
         41.6f,
         2,
         6.08f,
         false,
         false,
         false,
         2,
         EnemySpriteStyle::Slime,
         {{"_telegraphTicks", EnemyFieldOverride::Kind::Int, 16, 0.0, false},
          {"_restTicks", EnemyFieldOverride::Kind::Int, 6, 0.0, false}},
         54},
        {"SkeletonArcher", "SkeletonArcher", 3, 30.4f, 1, 5.6f, false, false, false, 3, EnemySpriteStyle::Archer, {}},
        {"CrimsonArcher",
         "SkeletonArcher",
         5,
         36.8f,
         1,
         5.6f,
         false,
         false,
         false,
         3,
         EnemySpriteStyle::Archer,
         {{"_burstCount", EnemyFieldOverride::Kind::Int, 2, 0.0, false}}},
        {"SkeletonKnight", "SkeletonKnight", 5, 27.2f, 1, 6.72f, false, false, false, 4, EnemySpriteStyle::Knight, {}, 72},
        {"CryptGuardian", "CryptGuardian", 16, 28.8f, 2, 9.28f, true, false, false, 5, EnemySpriteStyle::Boss, {}, 96},
        {"Generic", "Enemy", 3, 32.0f, 1, 6.08f, false, false, false, 2, EnemySpriteStyle::Generic, {}},
        {"BogToad", "BogToad", 4, 41.6f, 1, 5.76f, false, true, false, 12, EnemySpriteStyle::BogToad, {}},
        {"SporeMage", "SporeMage", 4, 32.0f, 1, 5.6f, false, true, false, 12, EnemySpriteStyle::SporeMage, {}},
        {"CinderImp", "CinderImp", 4, 48.0f, 1, 5.28f, false, false, true, 13, EnemySpriteStyle::CinderImp, {}},
        {"AbyssalWarden", "AbyssalWarden", 6, 35.2f, 2, 7.04f, false, false, true, 13, EnemySpriteStyle::AbyssalWarden, {}},
        {"MireHydra", "MireHydra", 22, 32.0f, 2, 9.6f, true, true, false, 14, EnemySpriteStyle::MireHydra, {}, 96},
        {"AbyssalLord", "AbyssalLord", 28, 38.4f, 2, 9.6f, true, false, true, 14, EnemySpriteStyle::AbyssalLord, {}, 90},
    };
    d.encounters = {
        {1, "early", 2, {{"Slime", "Slime"}, {"Slime", "SkeletonArcher"}}},
        {1, "early", 3, {{"Slime", "Slime", "SkeletonArcher"}}},
        {1, "mid", 2, {{"SkeletonKnight", "SkeletonArcher"}, {"Slime", "SkeletonKnight"}}},
        {1, "mid", 3, {{"Slime", "SkeletonArcher", "SkeletonKnight"}, {"Slime", "Slime", "SkeletonKnight"}}},
        {1, "deep", 2, {{"SkeletonKnight", "SkeletonArcher"}, {"SkeletonKnight", "SkeletonKnight"}}},
        {1, "deep", 3, {{"SkeletonKnight", "SkeletonArcher", "SkeletonArcher"}, {"SkeletonKnight", "SkeletonKnight", "SkeletonArcher"}}},
        {2, "early", 2, {{"BogToad", "BogToad"}, {"BogToad", "SporeMage"}}},
        {2, "early", 3, {{"BogToad", "BogToad", "SporeMage"}}},
        {2, "mid", 2, {{"BogToad", "SporeMage"}, {"SkeletonKnight", "SporeMage"}}},
        {2, "mid", 3, {{"BogToad", "SporeMage", "SkeletonKnight"}, {"BogToad", "BogToad", "SporeMage"}}},
        {2, "deep", 2, {{"SporeMage", "SkeletonKnight"}, {"BogToad", "SporeMage"}}},
        {2, "deep", 3, {{"BogToad", "SporeMage", "SporeMage"}, {"SkeletonKnight", "BogToad", "SporeMage"}}},
        {3, "early", 2, {{"CinderImp", "CinderImp"}, {"CinderImp", "SkeletonArcher"}}},
        {3, "early", 3, {{"CinderImp", "CinderImp", "SporeMage"}}},
        {3, "mid", 2, {{"AbyssalWarden", "CinderImp"}, {"AbyssalWarden", "SporeMage"}}},
        {3, "mid", 3, {{"CinderImp", "CinderImp", "AbyssalWarden"}, {"AbyssalWarden", "SporeMage", "CinderImp"}}},
        {3, "deep", 2, {{"AbyssalWarden", "AbyssalWarden"}, {"AbyssalWarden", "CinderImp"}}},
        {3, "deep", 3, {{"AbyssalWarden", "CinderImp", "CinderImp"}, {"AbyssalWarden", "AbyssalWarden", "CinderImp"}}},
    };
    d.relics = {
        {"HeartVessel", "Heart Vessel", "red", 0, 1, 1, 0, 1.0f, 0, 0, ""},
        {"KeenEdge", "Keen Edge", "cyan", 1, 0, 0, 1, 1.0f, 0, 0, ""},
        {"SwiftBoots", "Swift Boots", "green", 2, 0, 0, 0, 1.15f, 0, 0, ""},
        {"AegisCrest", "Aegis Crest", "gold", 3, 0, 0, 0, 1.0f, 3, 1, ""},
        {"VampiricFang", "Vampiric Fang", "purple", 4, 0, 0, 0, 1.0f, 0, 0, "RelicVampiricFang"},
        {"TideStrider", "Tide Strider", "cyan", 5, 0, 0, 0, 1.0f, 0, 0, "RelicTideStrider"},
        {"EmberWard", "Ember Ward", "red", 6, 0, 0, 0, 1.0f, 0, 0, "RelicEmberWard"},
        {"ChronoCharm", "Chrono Charm", "gold", 7, 0, 0, 0, 1.0f, 0, 0, "RelicChronoCharm"},
        {"TempestRing", "Tempest Ring", "cyan", 8, 0, 0, 0, 1.0f, 0, 0, "RelicTempestRing"},
        {"PrismShield", "Prism Shield", "cyan", 10, 0, 0, 0, 1.0f, 0, 0, "RelicPrismShield"},
        {"ShockBuckler", "Shock Buckler", "gold", 11, 0, 0, 0, 1.0f, 0, 0, "RelicShockBuckler"},
        {"IronBoots", "Iron Boots", "bone", 12, 0, 0, 0, 1.0f, 0, 0, "RelicIronBoots"},
        {"ShadowCloak", "Shadow Cloak", "purple", 13, 0, 0, 0, 1.0f, 0, 0, "RelicShadowCloak"},
        {"CrushingGauntlet", "Crushing Gauntlet", "red", 14, 0, 0, 0, 1.0f, 0, 0, "RelicCrushingGauntlet"},
    };
    d.skills = {
        {"WhirlwindSlash", "Whirlwind Slash", "SkillWhirlwindSlash", 90, 9},
        {"DashStrike", "Dash Strike", "SkillDashStrike", 120, 10},
        {"FlameWave", "Flame Wave", "SkillFlameWave", 90, 11},
    };
    d.weapons = {
        {"Sword", "Iron Sword", "PlayerSword", 16, 3},
        {"Spear", "Iron Spear", "PlayerSpear", 18, 4},
        {"Bow", "Hunter Bow", "PlayerBow", 22, 5},
        {"Greatsword", "Heavy Greatsword", "PlayerGreatsword", 22, 26, 0},
        {"Buckler", "Iron Buckler", "PlayerBuckler", 12, 27, 3},
    };
    return d;
}

// 층(기본 폴더, 모드 폴더들)마다 *.json 을 read 로 읽고 대소문자 검사를 한 뒤, 같은 이름은 위 층 것으로 바꿔 이름 순서대로
// LoadUnits 에 넘긴다. 데이터에는 모드 격리가 없어 대소문자 오류가 하나라도 있으면 실패한다
bool GameData::LoadDirectory(const std::filesystem::path& dir, std::string& error, loom::FolderReader read,
                             std::span<const std::filesystem::path> mods) {
    std::vector<std::vector<GameDataUnit>> layers;
    std::vector<std::vector<std::string>> layerNames;
    std::vector<std::string> modDirs;
    layers.reserve(mods.size() + 1);
    for (size_t layer = 0; layer <= mods.size(); layer++) {
        std::vector<loom::FolderFile> files;
        if (!read(layer == 0 ? dir : mods[layer - 1], ".json", "데이터", files, error)) {
            return false;
        }
        std::string modDir;
        if (layer > 0) {
            const std::u8string u8 = mods[layer - 1].generic_u8string();
            modDir.assign(u8.begin(), u8.end());
        }
        std::vector<std::string> names;
        names.reserve(files.size());
        std::vector<GameDataUnit>& units = layers.emplace_back();
        units.reserve(files.size());
        for (loom::FolderFile& file : files) {
            names.push_back(file.name);
            units.push_back({std::move(file.name), std::move(file.text), modDir});
        }
        layerNames.push_back(std::move(names));
        modDirs.push_back(std::move(modDir));
    }
    // 오류 줄은 LoadUnits 의 모드 파일 오류처럼 모드 데이터 폴더를 앞에 붙인다
    const std::vector<std::vector<loom::ModOverlayIssue>> issues = loom::CheckModOverlay(layerNames);
    std::string overlayError;
    for (size_t layer = 1; layer < issues.size(); layer++) {
        for (const loom::ModOverlayIssue& issue : issues[layer]) {
            overlayError += overlayError.empty() ? "" : "\n";
            overlayError += modDirs[layer] + ": " + issue.message;
        }
    }
    if (!overlayError.empty()) {
        error = std::move(overlayError);
        return false;
    }
    const std::vector<GameDataUnit> units = loom::OverlayByName(std::move(layers));
    return LoadUnits(units, error);
}

// 각 파일을 파서에 맡긴 뒤 파일끼리의 참조(저주 유물, 해금 대상)를 검사한다
bool GameData::LoadUnits(std::span<const GameDataUnit> units, std::string& error) {
    // 파일 이름으로 종류를 가려 각 파서에 맡긴다. 목록에 없는 이름은 무시한다
    auto parse = [this](const GameDataUnit& u, std::string& why) {
        if (u.name == "enemies.json") {
            return ParseEnemiesJson(u.content, enemies, why);
        }
        if (u.name == "encounters.json") {
            return ParseEncountersJson(u.content, encounters, why);
        }
        if (u.name == "relics.json") {
            return ParseRelicsJson(u.content, relics, why);
        }
        if (u.name == "skills.json") {
            return ParseSkillsJson(u.content, skills, why);
        }
        if (u.name == "weapons.json") {
            return ParseWeaponsJson(u.content, weapons, why);
        }
        if (u.name == "combat.json") {
            return ParseCombatJson(u.content, combat, why);
        }
        if (u.name == "shop.json") {
            return ParseShopJson(u.content, shop, why);
        }
        if (u.name == "upgrades.json") {
            return ParseUpgradesJson(u.content, upgrades, why);
        }
        if (u.name == "unlocks.json") {
            return ParseUnlocksJson(u.content, meta, why);
        }
        if (u.name == "curse.json") {
            return ParseCurseJson(u.content, curse, why);
        }
        return true;
    };
    for (const GameDataUnit& u : units) {
        if (!parse(u, error)) {
            if (!u.modDir.empty()) {
                error = u.modDir + ": " + error;
            }
            return false;
        }
    }
    for (const std::string& id : curse.relics) {
        if (!FindRelic(id)) {
            error = "curse.json: 유물 정의가 없다: " + id;
            return false;
        }
    }
    // 해금은 모든 정의를 읽은 뒤에야 대상이 있는지 알 수 있다
    for (const UnlockDef& def : meta.unlocks) {
        const bool exists = (def.kind == UnlockKind::Relic && FindRelic(def.id)) ||
                            (def.kind == UnlockKind::Weapon && FindWeapon(def.id)) ||
                            (def.kind == UnlockKind::Skill && FindSkill(def.id));
        if (!exists) {
            error = "unlocks.json: 해금 대상 정의가 없다: " + def.id;
            return false;
        }
        if (def.id == combat.defaultWeapon || def.id == combat.defaultSkill) {
            error = "unlocks.json: 기본 무기·기본 스킬은 해금 목록에 올릴 수 없다: " + def.id;
            return false;
        }
    }
    return true;
}

// 스케줄러가 스폰할 때 보는 것(필드 이름, FieldAcceptsType)을 로드할 때 미리 본다
std::string GameData::CheckEnemyFields(const loom::Module& module) const {
    for (const EnemyDef& def : enemies) {
        const int script = module.FindScript(def.script);
        if (script < 0) {
            continue;
        }
        const loom::ScriptInfo& info = module.scripts[static_cast<size_t>(script)];
        for (const EnemyFieldOverride& ov : def.fields) {
            const int field = info.FindField(ov.name);
            if (field < 0) {
                return "enemies.json: " + def.id + " 의 fields 에 " + def.script + " 스크립트에 없는 필드가 있다: " +
                       ov.name;
            }
            const loom::ValueType want = info.fields[static_cast<size_t>(field)].type;
            const loom::ValueType given = ov.ToValue().type;
            if (!loom::FieldAcceptsType(want, given)) {
                return "enemies.json: " + def.id + " 의 fields." + ov.name + " 타입이 " + def.script +
                       " 스크립트 필드와 맞지 않는다(기대: " + loom::TypeName(want) + ", 받은 값: " +
                       loom::TypeName(given) + ")";
            }
        }
    }
    return {};
}

const UnlockDef* GameData::FindUnlock(std::string_view id) const {
    for (const UnlockDef& def : meta.unlocks) {
        if (def.id == id) {
            return &def;
        }
    }
    return nullptr;
}

std::string_view GameData::UnlockName(const UnlockDef& def) const {
    switch (def.kind) {
        case UnlockKind::Relic:
            if (const RelicDef* r = FindRelic(def.id)) return r->name;
            break;
        case UnlockKind::Weapon:
            if (const WeaponDef* w = FindWeapon(def.id)) return w->name;
            break;
        case UnlockKind::Skill:
            if (const SkillDef* s = FindSkill(def.id)) return s->name;
            break;
    }
    return def.id;
}

const ShopItemDef* GameData::FindShopItem(std::string_view id) const {
    for (const ShopItemDef& item : shop.items) {
        if (item.id == id) {
            return &item;
        }
    }
    return nullptr;
}

const UpgradeDef* GameData::FindUpgrade(std::string_view id) const {
    for (const UpgradeDef& u : upgrades) {
        if (u.id == id) {
            return &u;
        }
    }
    return nullptr;
}

int ShopPriceOnFloor(const ShopConfig& shop, int basePrice, int floorNumber) {
    const float scale = 1.0f + shop.floorPriceStep * static_cast<float>(std::max(0, floorNumber - 1));
    return std::max(1, static_cast<int>(std::lround(static_cast<float>(basePrice) * scale)));
}

namespace {

// 강화·상점 물건이 공유하는 효과 필드를 "ATK +1, Heal 2" 꼴 한 줄로 만든다. 0(배율은 1)인 효과는 뺀다
std::string DescribeEffects(int attackDamage, int maxHp, int heal, int guardStamina, int shield, float rollCooldownScale) {
    std::string out;
    auto add = [&](std::string part) {
        if (!out.empty()) {
            out += ", ";
        }
        out += part;
    };
    if (attackDamage > 0) add("ATK +" + std::to_string(attackDamage));
    if (maxHp > 0) add("Max HP +" + std::to_string(maxHp));
    if (heal > 0) add("Heal " + std::to_string(heal));
    if (guardStamina > 0) add("Guard +" + std::to_string(guardStamina));
    if (shield > 0) add("Shield +" + std::to_string(shield));
    const int rollPercent = static_cast<int>(std::lround((1.0f - rollCooldownScale) * 100.0f));
    if (rollPercent != 0) add("Roll CD " + std::string(rollPercent > 0 ? "-" : "+") + std::to_string(std::abs(rollPercent)) + "%");
    return out;
}

}  // namespace

std::string DescribeUpgrade(const UpgradeDef& def) {
    return DescribeEffects(def.attackDamage, def.maxHp, def.heal, def.guardStamina, 0, def.rollCooldownScale);
}

std::string DescribeShopItem(const ShopItemDef& def) {
    return DescribeEffects(0, def.maxHp, def.heal, def.guardStamina, def.shield, def.rollCooldownScale);
}

const EnemyDef* GameData::FindEnemy(std::string_view id) const {
    for (const EnemyDef& e : enemies) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

const RelicDef* GameData::FindRelic(std::string_view id) const {
    for (const RelicDef& r : relics) {
        if (r.id == id) {
            return &r;
        }
    }
    return nullptr;
}

const SkillDef* GameData::FindSkill(std::string_view id) const {
    for (const SkillDef& s : skills) {
        if (s.id == id) {
            return &s;
        }
    }
    return nullptr;
}

const WeaponDef* GameData::FindWeapon(std::string_view id) const {
    for (const WeaponDef& w : weapons) {
        if (w.id == id) {
            return &w;
        }
    }
    return nullptr;
}

std::vector<std::string> GameData::PickEncounter(std::string_view tier, size_t slotCount, uint64_t variantSeed) const {
    return PickEncounter(1, tier, slotCount, variantSeed);
}

// 층·등급·슬롯 수가 맞는 조우 변형을 variantSeed 로 결정적으로 고른다. 슬롯이 변형보다 많으면 마지막 적으로 채운다.
// 슬롯 수는 2칸 이하와 3칸 이상 두 묶음으로 본다. 해당 층에 항목이 없으면 1층 항목으로, 그것도 없으면 슬라임으로 대체한다
std::vector<std::string> GameData::PickEncounter(int floor, std::string_view tier, size_t slotCount,
                                                 uint64_t variantSeed) const {
    int targetSlots = slotCount <= 2 ? 2 : 3;
    for (const EncounterEntry& e : encounters) {
        if (e.floor == floor && e.tier == tier && e.slots == targetSlots && !e.variants.empty()) {
            const auto& chosen = e.variants[static_cast<size_t>(variantSeed % e.variants.size())];
            std::vector<std::string> result;
            result.reserve(slotCount);
            for (size_t i = 0; i < slotCount; ++i) {
                result.push_back(chosen[std::min(i, chosen.size() - 1)]);
            }
            return result;
        }
    }
    if (floor != 1) {
        return PickEncounter(1, tier, slotCount, variantSeed);
    }
    return std::vector<std::string>(slotCount, "Slime");
}

}  // namespace game
