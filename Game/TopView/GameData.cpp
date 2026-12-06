#include "GameData.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <unordered_set>

#include "Loom/RuntimeTools.h"

namespace game {
namespace {

// 외부 의존성 없는 최소 JSON 재귀 하강 파서. 데이터 파일 스키마에 필요한 값(문자열·정수·실수·불리언·배열·객체)만
// 다루고, 모르는 키는 SkipValue 로 건너뛴다. 오류에는 입력 위치(바이트 오프셋)를 붙인다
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

    // 다음 숫자 토큰에 소수점이나 지수가 있으면 실수로 본다(정수 필드에 실수가 오는 오류를 구분하는 용도)
    bool NextNumberIsFloat() {
        SkipWs();
        size_t i = pos_;
        if (i < src_.size() && src_[i] == '-') i++;
        while (i < src_.size() &&
               (std::isdigit(static_cast<unsigned char>(src_[i])) || src_[i] == '.' || src_[i] == 'e' ||
                src_[i] == 'E' || src_[i] == '+' || src_[i] == '-')) {
            if (src_[i] == '.' || src_[i] == 'e' || src_[i] == 'E') {
                return true;
            }
            i++;
        }
        return false;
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
        errno = 0;
        long long val = std::strtoll(numStr.c_str(), &endPtr, 10);
        if (endPtr != numStr.c_str() + numStr.size()) {
            error = "JSON 정수 파싱 실패 (위치 " + std::to_string(start) + ")";
            return false;
        }
        if (errno == ERANGE || val < INT_MIN || val > INT_MAX) {
            error = "JSON 정수가 int 범위를 넘는다 (위치 " + std::to_string(start) + ")";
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
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            pos_++;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                pos_++;
            }
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                error = "JSON 지수 뒤 숫자가 필요하다 (위치 " + std::to_string(start) + ")";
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

// Parse*Json 은 모두 같은 규칙이다. 전체를 검증해 임시 목록에 담고 성공했을 때만 out 을 바꾼다
// (실패하면 기존 데이터를 그대로 둔다). 아래부터 적 정의 파서다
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
                    } else if (key == "speed") {
                        if (!p.ParseFloat(def.speed, error)) return false;
                    } else if (key == "damage") {
                        if (!p.ParseInt(def.damage, error)) return false;
                    } else if (key == "fields") {
                        if (!p.Consume('{', error)) return false;
                        if (p.Peek() != '}') {
                            while (true) {
                                EnemyFieldOverride ov;
                                if (!p.ParseString(ov.name, error) || !p.Consume(':', error)) return false;
                                char nc = p.Peek();
                                if (nc == 't' || nc == 'f') {
                                    ov.kind = EnemyFieldOverride::Kind::Bool;
                                    if (!p.ParseBool(ov.boolValue, error)) return false;
                                } else {
                                    if (p.NextNumberIsFloat()) {
                                        float fv = 0.0f;
                                        if (!p.ParseFloat(fv, error)) return false;
                                        ov.kind = EnemyFieldOverride::Kind::Float;
                                        ov.floatValue = static_cast<double>(fv);
                                    } else {
                                        int iv = 0;
                                        if (!p.ParseInt(iv, error)) return false;
                                        ov.kind = EnemyFieldOverride::Kind::Int;
                                        ov.intValue = iv;
                                    }
                                }
                                def.fields.push_back(std::move(ov));
                                if (p.Peek() == ',') {
                                    std::string dummy;
                                    p.Consume(',', dummy);
                                    continue;
                                }
                                break;
                            }
                        }
                        if (!p.Consume('}', error)) return false;
                    } else if (key == "radius") {
                        if (!p.ParseFloat(def.radius, error)) return false;
                    } else if (key == "isBoss") {
                        if (!p.ParseBool(def.isBoss, error)) return false;
                    } else if (key == "ignoresWater") {
                        if (!p.ParseBool(def.ignoresWater, error)) return false;
                    } else if (key == "ignoresLava") {
                        if (!p.ParseBool(def.ignoresLava, error)) return false;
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
                    if (key == "floor") {
                        if (!p.ParseInt(entry.floor, error)) return false;
                    } else if (key == "tier") {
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
                    } else if (key == "color") {
                        if (!p.ParseString(def.color, error)) return false;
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

// skills.json·weapons.json 처럼 id, name, script, cooldownTicks 를 공유하는 배열을 읽는다. fileName 은 오류 문구 앞에 붙는다.
// extra(key, parser, def, error) 는 그 파일만의 키를 읽고 1(읽음)·0(모르는 키)·-1(오류)을 돌려주며, validate(def, error) 는
// 항목 하나를 다 읽은 뒤 그 파일만의 범위를 확인한다
template <class Def, class Extra, class Validate>
bool ParseScriptDefsJson(std::string_view json, std::vector<Def>& out, std::string& error, std::string_view fileName,
                         Extra extra, Validate validate) {
    const std::string prefix = std::string(fileName) + ": ";
    JsonParser p(json);
    if (!p.Consume('[', error)) return false;
    std::vector<Def> parsed;
    std::unordered_set<std::string> seenIds;

    if (p.Peek() != ']') {
        while (true) {
            if (!p.Consume('{', error)) return false;
            Def def;
            bool hasId = false;
            bool hasName = false;
            bool hasScript = false;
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
                    } else if (key == "script") {
                        if (!p.ParseString(def.script, error)) return false;
                        hasScript = !def.script.empty();
                    } else if (key == "cooldownTicks") {
                        if (!p.ParseInt(def.cooldownTicks, error)) return false;
                    } else {
                        const int handled = extra(key, p, def, error);
                        if (handled < 0) return false;
                        if (handled == 0 && !p.SkipValue(error)) return false;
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
            if (!hasId || !hasName || !hasScript) {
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
        error = prefix + "배열 뒤에 불필요한 문자가 있다";
        return false;
    }
    out = std::move(parsed);
    return true;
}

// skills.json: 공통 키에 atlasCol(0~15, 필수)을 더 읽는다
bool ParseSkillsJson(std::string_view json, std::vector<SkillDef>& out, std::string& error) {
    return ParseScriptDefsJson(
        json, out, error, "skills.json",
        [](const std::string& key, JsonParser& p, SkillDef& def, std::string& err) {
            if (key == "atlasCol") return p.ParseInt(def.atlasCol, err) ? 1 : -1;
            return 0;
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
        [](const std::string& key, JsonParser& p, WeaponDef& def, std::string& err) {
            if (key == "atlasCol") return p.ParseInt(def.atlasCol, err) ? 1 : -1;
            if (key == "parryWindowBonusTicks") return p.ParseInt(def.parryWindowBonusTicks, err) ? 1 : -1;
            return 0;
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
    JsonParser p(json);
    if (!p.Consume('{', error)) return false;
    ShopConfig cfg;
    std::unordered_set<std::string> seenIds;
    auto next = [&]() {
        if (p.Peek() == ',') {
            std::string dummy;
            p.Consume(',', dummy);
            return true;
        }
        return false;
    };
    auto parseItem = [&](ShopItemDef& item) -> bool {
        if (!p.Consume('{', error)) return false;
        if (p.Peek() != '}') {
            do {
                std::string key;
                if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                bool ok = true;
                if (key == "id") ok = p.ParseString(item.id, error);
                else if (key == "name") ok = p.ParseString(item.name, error);
                else if (key == "shelf") ok = p.ParseInt(item.shelf, error);
                else if (key == "price") ok = p.ParseInt(item.price, error);
                else if (key == "heal") ok = p.ParseInt(item.heal, error);
                else if (key == "maxHp") ok = p.ParseInt(item.maxHp, error);
                else if (key == "guardStamina") ok = p.ParseInt(item.guardStamina, error);
                else if (key == "shield") ok = p.ParseInt(item.shield, error);
                else if (key == "rollCooldownScale") ok = p.ParseFloat(item.rollCooldownScale, error);
                else if (key == "atlasCol") ok = p.ParseInt(item.atlasCol, error);
                else ok = p.SkipValue(error);
                if (!ok) return false;
            } while (next());
        }
        if (!p.Consume('}', error)) return false;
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
        return true;
    };

    if (p.Peek() != '}') {
        do {
            std::string key;
            if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
            if (key == "relicPrice") {
                if (!p.ParseInt(cfg.relicPrice, error)) return false;
            } else if (key == "floorPriceStep") {
                if (!p.ParseFloat(cfg.floorPriceStep, error)) return false;
            } else if (key == "items") {
                if (!p.Consume('[', error)) return false;
                if (p.Peek() != ']') {
                    do {
                        ShopItemDef item;
                        if (!parseItem(item)) return false;
                        cfg.items.push_back(std::move(item));
                    } while (next());
                }
                if (!p.Consume(']', error)) return false;
            } else if (!p.SkipValue(error)) {
                return false;
            }
        } while (next());
    }
    if (!p.Consume('}', error)) return false;
    if (!p.AtEnd()) {
        error = "shop.json: 객체 뒤에 불필요한 문자가 있다";
        return false;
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
    JsonParser p(json);
    if (!p.Consume('{', error)) return false;
    MetaConfig cfg;
    std::unordered_set<std::string> seenIds;
    auto next = [&]() {
        if (p.Peek() == ',') {
            std::string dummy;
            p.Consume(',', dummy);
            return true;
        }
        return false;
    };
    auto parseUnlock = [&](UnlockDef& def) -> bool {
        if (!p.Consume('{', error)) return false;
        std::string kind;
        if (p.Peek() != '}') {
            do {
                std::string key;
                if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                bool ok = true;
                if (key == "id") ok = p.ParseString(def.id, error);
                else if (key == "kind") ok = p.ParseString(kind, error);
                else if (key == "cost") ok = p.ParseInt(def.cost, error);
                else ok = p.SkipValue(error);
                if (!ok) return false;
            } while (next());
        }
        if (!p.Consume('}', error)) return false;
        if (def.id.empty()) {
            error = "unlocks.json: 해금의 id 는 필수다";
            return false;
        }
        if (kind == "relic") def.kind = UnlockKind::Relic;
        else if (kind == "weapon") def.kind = UnlockKind::Weapon;
        else if (kind == "skill") def.kind = UnlockKind::Skill;
        else {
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
        return true;
    };

    if (p.Peek() != '}') {
        do {
            std::string key;
            if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
            if (key == "shardsPerRoom") {
                if (!p.ParseInt(cfg.shardsPerRoom, error)) return false;
            } else if (key == "shardsPerBoss") {
                if (!p.ParseInt(cfg.shardsPerBoss, error)) return false;
            } else if (key == "unlocks") {
                if (!p.Consume('[', error)) return false;
                if (p.Peek() != ']') {
                    do {
                        UnlockDef def;
                        if (!parseUnlock(def)) return false;
                        cfg.unlocks.push_back(std::move(def));
                    } while (next());
                }
                if (!p.Consume(']', error)) return false;
            } else if (!p.SkipValue(error)) {
                return false;
            }
        } while (next());
    }
    if (!p.Consume('}', error)) return false;
    if (!p.AtEnd()) {
        error = "unlocks.json: 객체 뒤에 불필요한 문자가 있다";
        return false;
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
    JsonParser p(json);
    if (!p.Consume('{', error)) return false;
    CurseConfig cfg;
    auto next = [&]() {
        if (p.Peek() == ',') {
            std::string dummy;
            p.Consume(',', dummy);
            return true;
        }
        return false;
    };
    if (p.Peek() != '}') {
        do {
            std::string key;
            if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
            if (key == "hpCost") {
                if (!p.ParseInt(cfg.hpCost, error)) return false;
            } else if (key == "gold") {
                if (!p.ParseInt(cfg.gold, error)) return false;
            } else if (key == "relics") {
                if (!p.Consume('[', error)) return false;
                if (p.Peek() != ']') {
                    do {
                        std::string id;
                        if (!p.ParseString(id, error)) return false;
                        if (id.empty() || std::find(cfg.relics.begin(), cfg.relics.end(), id) != cfg.relics.end()) {
                            error = "curse.json: relics 에 빈 id 나 중복 id 가 있다: " + id;
                            return false;
                        }
                        cfg.relics.push_back(std::move(id));
                    } while (next());
                }
                if (!p.Consume(']', error)) return false;
            } else if (!p.SkipValue(error)) {
                return false;
            }
        } while (next());
    }
    if (!p.Consume('}', error)) return false;
    if (!p.AtEnd()) {
        error = "curse.json: 객체 뒤에 불필요한 문자가 있다";
        return false;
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
    JsonParser p(json);
    if (!p.Consume('[', error)) return false;
    std::vector<UpgradeDef> parsed;
    std::unordered_set<std::string> seenIds;
    auto next = [&]() {
        if (p.Peek() == ',') {
            std::string dummy;
            p.Consume(',', dummy);
            return true;
        }
        return false;
    };
    if (p.Peek() != ']') {
        do {
            if (!p.Consume('{', error)) return false;
            UpgradeDef def;
            if (p.Peek() != '}') {
                do {
                    std::string key;
                    if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                    bool ok = true;
                    if (key == "id") ok = p.ParseString(def.id, error);
                    else if (key == "name") ok = p.ParseString(def.name, error);
                    else if (key == "atlasCol") ok = p.ParseInt(def.atlasCol, error);
                    else if (key == "attackDamage") ok = p.ParseInt(def.attackDamage, error);
                    else if (key == "maxHp") ok = p.ParseInt(def.maxHp, error);
                    else if (key == "heal") ok = p.ParseInt(def.heal, error);
                    else if (key == "guardStamina") ok = p.ParseInt(def.guardStamina, error);
                    else if (key == "rollCooldownScale") ok = p.ParseFloat(def.rollCooldownScale, error);
                    else ok = p.SkipValue(error);
                    if (!ok) return false;
                } while (next());
            }
            if (!p.Consume('}', error)) return false;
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
        } while (next());
    }
    if (!p.Consume(']', error)) return false;
    if (!p.AtEnd()) {
        error = "upgrades.json: 배열 뒤에 불필요한 문자가 있다";
        return false;
    }
    out = std::move(parsed);
    return true;
}

bool ParseCombatJson(std::string_view json, CombatConfig& out, std::string& error) {
    JsonParser p(json);
    if (!p.Consume('{', error)) return false;
    CombatConfig cfg = out;

    auto parseObject = [&](auto&& onKey) -> bool {
        if (!p.Consume('{', error)) return false;
        if (p.Peek() != '}') {
            while (true) {
                std::string key;
                if (!p.ParseString(key, error) || !p.Consume(':', error)) return false;
                if (!onKey(key)) return false;
                if (p.Peek() == ',') {
                    std::string dummy;
                    p.Consume(',', dummy);
                    continue;
                }
                break;
            }
        }
        return p.Consume('}', error);
    };

    if (p.Peek() != '}') {
        while (true) {
            std::string section;
            if (!p.ParseString(section, error) || !p.Consume(':', error)) return false;
            if (section == "player") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "maxHp") return p.ParseInt(cfg.playerMaxHp, error);
                        if (k == "speed") return p.ParseFloat(cfg.playerSpeed, error);
                        if (k == "radius") return p.ParseFloat(cfg.playerRadius, error);
                        if (k == "attackDamage") return p.ParseInt(cfg.playerAttackDamage, error);
                        if (k == "attackRange") return p.ParseFloat(cfg.playerAttackRange, error);
                        if (k == "guardStamina") return p.ParseInt(cfg.playerGuardStamina, error);
                        if (k == "defaultSkill") return p.ParseString(cfg.defaultSkill, error);
                        if (k == "defaultWeapon") return p.ParseString(cfg.defaultWeapon, error);
                        return p.SkipValue(error);
                    })) {
                    return false;
                }
            } else if (section == "attack") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "cooldownTicks") return p.ParseInt(cfg.attackCooldownTicks, error);
                        if (k == "visualTicks") return p.ParseInt(cfg.attackVisualTicks, error);
                        if (k == "sweepTicks") return p.ParseInt(cfg.attackSweepTicks, error);
                        if (k == "arcCos") return p.ParseFloat(cfg.attackArcCos, error);
                        if (k == "beamSpeed") return p.ParseFloat(cfg.beamSpeed, error);
                        if (k == "beamMaxDistance") return p.ParseFloat(cfg.beamMaxDistance, error);
                        if (k == "beamRadius") return p.ParseFloat(cfg.beamRadius, error);
                        return p.SkipValue(error);
                    })) {
                    return false;
                }
            } else if (section == "charge") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "ticks") return p.ParseInt(cfg.chargeTicks, error);
                        if (k == "moveSpeedScale") return p.ParseFloat(cfg.chargeMoveSpeedScale, error);
                        if (k == "spinTicks") return p.ParseInt(cfg.spinTicks, error);
                        if (k == "spinRadius") return p.ParseFloat(cfg.spinRadius, error);
                        if (k == "spinDamageScale") return p.ParseInt(cfg.spinDamageScale, error);
                        if (k == "spinKnockbackScale") return p.ParseFloat(cfg.spinKnockbackScale, error);
                        return p.SkipValue(error);
                    })) {
                    return false;
                }
            } else if (section == "guard") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "moveSpeedScale") return p.ParseFloat(cfg.guardMoveSpeedScale, error);
                        if (k == "frontDotMin") return p.ParseFloat(cfg.shieldFrontDotMin, error);
                        if (k == "baseParryWindowTicks") return p.ParseInt(cfg.baseParryWindowTicks, error);
                        if (k == "minParryWindowTicks") return p.ParseInt(cfg.minParryWindowTicks, error);
                        if (k == "parryDecayStepTicks") return p.ParseInt(cfg.parryDecayStepTicks, error);
                        if (k == "parryRecoveryTicks") return p.ParseInt(cfg.parryRecoveryTicks, error);
                        if (k == "staminaRegenDelayTicks") return p.ParseInt(cfg.guardStaminaRegenDelayTicks, error);
                        if (k == "breakStunTicks") return p.ParseInt(cfg.guardBreakStunTicks, error);
                        if (k == "breakDamage") return p.ParseInt(cfg.guardBreakDamage, error);
                        if (k == "parryCounterTicks") return p.ParseInt(cfg.parryCounterTicks, error);
                        if (k == "parryCounterDamageBonus") return p.ParseInt(cfg.parryCounterDamageBonus, error);
                        if (k == "parryCounterBeamRangeScale") return p.ParseFloat(cfg.parryCounterBeamRangeScale, error);
                        return p.SkipValue(error);
                    })) {
                    return false;
                }
            } else if (section == "roll") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "durationTicks") return p.ParseInt(cfg.rollDurationTicks, error);
                        if (k == "iFrameTicks") return p.ParseInt(cfg.rollIFrameTicks, error);
                        if (k == "speedScale") return p.ParseFloat(cfg.rollSpeedScale, error);
                        if (k == "recoverySpeedScale") return p.ParseFloat(cfg.rollRecoverySpeedScale, error);
                        if (k == "cooldownTicks") return p.ParseInt(cfg.rollCooldownTicks, error);
                        return p.SkipValue(error);
                    })) {
                    return false;
                }
            } else if (section == "knockback") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "ticks") return p.ParseInt(cfg.knockbackTicks, error);
                        if (k == "decay") return p.ParseFloat(cfg.knockbackDecay, error);
                        if (k == "swordSpeed") return p.ParseFloat(cfg.swordKnockbackSpeed, error);
                        if (k == "guardSpeed") return p.ParseFloat(cfg.guardKnockbackSpeed, error);
                        if (k == "hurtSpeed") return p.ParseFloat(cfg.hurtKnockbackSpeed, error);
                        if (k == "parryEnemySpeed") return p.ParseFloat(cfg.parryEnemyKnockbackSpeed, error);
                        if (k == "parryStunTicks") return p.ParseInt(cfg.parryStunTicks, error);
                        if (k == "reflectedProjectileSpeedScale")
                            return p.ParseFloat(cfg.reflectedProjectileSpeedScale, error);
                        if (k == "reflectedProjectileDamageBonus")
                            return p.ParseInt(cfg.reflectedProjectileDamageBonus, error);
                        if (k == "swordHitstopTicks") return p.ParseInt(cfg.swordHitstopTicks, error);
                        if (k == "parryHitstopTicks") return p.ParseInt(cfg.parryHitstopTicks, error);
                        if (k == "playerHurtHitstopTicks") return p.ParseInt(cfg.playerHurtHitstopTicks, error);
                        return p.SkipValue(error);
                    })) {
                    return false;
                }
            } else if (section == "drops") {
                if (!parseObject([&](const std::string& k) {
                        if (k == "maxShield") return p.ParseInt(cfg.maxShield, error);
                        if (k == "orbAttackBonus") return p.ParseInt(cfg.orbAttackBonus, error);
                        if (k == "orbSpeedScale") return p.ParseFloat(cfg.orbSpeedScale, error);
                        return p.SkipValue(error);
                    })) {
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
    if (!p.AtEnd()) {
        error = "combat.json: 객체 뒤에 불필요한 문자가 있다";
        return false;
    }
    if (cfg.playerMaxHp <= 0 || cfg.playerSpeed <= 0.0f || cfg.playerRadius <= 0.0f ||
        cfg.playerAttackDamage <= 0 || cfg.playerAttackRange <= 0.0f || cfg.rollDurationTicks <= 0) {
        error = "combat.json: 기본 플레이어/구르기 수치는 양수여야 한다";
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
        {"Slime", "Slime", 3, 32.0f, 1, 5.44f, false, false, false, 2, EnemySpriteStyle::Slime, {}},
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
          {"_restTicks", EnemyFieldOverride::Kind::Int, 6, 0.0, false}}},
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
        {"SkeletonKnight", "SkeletonKnight", 5, 27.2f, 1, 6.72f, false, false, false, 4, EnemySpriteStyle::Knight, {}},
        {"CryptGuardian", "CryptGuardian", 16, 28.8f, 2, 9.28f, true, false, false, 5, EnemySpriteStyle::Boss, {}},
        {"Generic", "Enemy", 3, 32.0f, 1, 6.08f, false, false, false, 2, EnemySpriteStyle::Generic, {}},
        {"BogToad", "BogToad", 4, 41.6f, 1, 5.76f, false, true, false, 12, EnemySpriteStyle::BogToad, {}},
        {"SporeMage", "SporeMage", 4, 32.0f, 1, 5.6f, false, true, false, 12, EnemySpriteStyle::SporeMage, {}},
        {"CinderImp", "CinderImp", 4, 48.0f, 1, 5.28f, false, false, true, 13, EnemySpriteStyle::CinderImp, {}},
        {"AbyssalWarden", "AbyssalWarden", 6, 35.2f, 2, 7.04f, false, false, true, 13, EnemySpriteStyle::AbyssalWarden, {}},
        {"MireHydra", "MireHydra", 22, 32.0f, 2, 9.6f, true, true, false, 14, EnemySpriteStyle::MireHydra, {}},
        {"AbyssalLord", "AbyssalLord", 28, 38.4f, 2, 9.6f, true, false, true, 14, EnemySpriteStyle::AbyssalLord, {}},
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

// 디렉터리의 *.json 을 read 로 파일 이름 순서대로 읽어 LoadUnits 에 넘긴다
bool GameData::LoadDirectory(const std::filesystem::path& dir, std::string& error, loom::FolderReader read) {
    std::vector<loom::FolderFile> files;
    if (!read(dir, ".json", "데이터", files, error)) {
        return false;
    }
    std::vector<GameDataUnit> units;
    units.reserve(files.size());
    for (loom::FolderFile& file : files) {
        units.push_back({std::move(file.name), std::move(file.text)});
    }
    return LoadUnits(units, error);
}

// 파일 이름으로 종류를 가려 각 파서에 맡긴다. 목록에 없는 이름은 무시한다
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
        } else if (u.name == "skills.json") {
            if (!ParseSkillsJson(u.content, skills, error)) {
                return false;
            }
        } else if (u.name == "weapons.json") {
            if (!ParseWeaponsJson(u.content, weapons, error)) {
                return false;
            }
        } else if (u.name == "combat.json") {
            if (!ParseCombatJson(u.content, combat, error)) {
                return false;
            }
        } else if (u.name == "shop.json") {
            if (!ParseShopJson(u.content, shop, error)) {
                return false;
            }
        } else if (u.name == "upgrades.json") {
            if (!ParseUpgradesJson(u.content, upgrades, error)) {
                return false;
            }
        } else if (u.name == "unlocks.json") {
            if (!ParseUnlocksJson(u.content, meta, error)) {
                return false;
            }
        } else if (u.name == "curse.json") {
            if (!ParseCurseJson(u.content, curse, error)) {
                return false;
            }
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
