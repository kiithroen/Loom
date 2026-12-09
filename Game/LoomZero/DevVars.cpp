#ifdef LOOM_DEV
#include "DevVars.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <system_error>

namespace loomzero {
namespace {

constexpr DevVar BoolVar(const char* name, const char* group, bool PracticeSettings::* member, const char* help) {
    return {name, group, DevVarKind::Bool, member, nullptr, nullptr, nullptr, nullptr, nullptr, 0, 0.0, 1.0, 0.0f, help};
}
constexpr DevVar IntVar(const char* name, const char* group, int PracticeSettings::* member, int min, int max, float dragSpeed,
                        const char* help) {
    return {name, group, DevVarKind::Int, nullptr, member, nullptr, nullptr, nullptr, nullptr, 0, static_cast<double>(min),
            static_cast<double>(max), dragSpeed, help};
}
constexpr DevVar FloatVar(const char* name, const char* group, float PracticeSettings::* member, float min, float max,
                          float dragSpeed, const char* help) {
    return {name, group, DevVarKind::Float, nullptr, nullptr, member, nullptr, nullptr, nullptr, 0, static_cast<double>(min),
            static_cast<double>(max), dragSpeed, help};
}
// enum 필드. 값은 0..Count-1 의 정수로 다루고 이름은 NameOf(호스트 enum 과 같은 이름)다
template <typename E, E PracticeSettings::* Member, const char* (*NameOf)(E), int Count>
constexpr DevVar EnumVar(const char* name, const char* group, const char* help) {
    return {name,
            group,
            DevVarKind::Enum,
            nullptr,
            nullptr,
            nullptr,
            [](const PracticeSettings& s) { return static_cast<int>(s.*Member); },
            [](PracticeSettings& s, int value) { s.*Member = static_cast<E>(value); },
            [](int value) { return NameOf(static_cast<E>(value)); },
            Count,
            0.0,
            static_cast<double>(Count - 1),
            0.0f,
            help};
}

constexpr DevVar kVars[] = {
    BoolVar("godMode", kDevGroupToggles, &PracticeSettings::godMode,
            "Mobs, attack boxes, enemy shots and spikes deal no damage to the player. Pits still kill."),
    BoolVar("mobsInvincible", kDevGroupToggles, &PracticeSettings::mobsInvincible,
            "Hits on mobs flash and are logged but do not reduce their hp."),
    IntVar("dummyHp", kDevGroupDummy, &PracticeSettings::dummyHp, 1, 100000, 1.5f, "Dummy hp. Read when the dummy spawns."),
    IntVar("dummyContactDamage", kDevGroupDummy, &PracticeSettings::dummyContactDamage, 0, 1000, 0.1f,
           "Damage the dummy deals on contact. Applies from its next cycle."),
    EnumVar<DummyFire, &PracticeSettings::dummyFire, DummyFireName, kDummyFireCount>(
        "dummyFire", kDevGroupDummy, "How the dummy fires: None, Straight (ahead), Aimed (at the player) or Spread."),
    IntVar("dummyFireIntervalTicks", kDevGroupDummy, &PracticeSettings::dummyFireIntervalTicks, 1, 100000, 0.5f,
           "Ticks between dummy volleys."),
    FloatVar("dummyShotSpeed", kDevGroupDummy, &PracticeSettings::dummyShotSpeed, 0.0f, 2000.0f, 1.0f, "Dummy shot speed in px/s."),
    IntVar("dummyShotDamage", kDevGroupDummy, &PracticeSettings::dummyShotDamage, 0, 1000, 0.1f, "Damage of each dummy shot."),
    EnumVar<ShotKind, &PracticeSettings::dummyShotKind, ShotKindName, kShotKindCount>(
        "dummyShotKind", kDevGroupDummy, "Dummy shot kind. Hard shots bounce off the saber instead of being cut."),
    IntVar("dummySpreadCount", kDevGroupDummy, &PracticeSettings::dummySpreadCount, 1, 32, 0.1f, "Shots per Spread volley."),
    FloatVar("dummySpreadDeg", kDevGroupDummy, &PracticeSettings::dummySpreadDeg, 0.0f, 180.0f, 0.5f,
             "Angle between neighbouring Spread shots in degrees."),
};

// 집계 초기화가 받는 초기값 수로 PracticeSettings 의 필드 수를 센다. 필드가 모두 스칼라·enum 이라 중괄호 생략이 끼지 않는다
struct AnyField {
    template <typename T>
    constexpr operator T() const noexcept {
        return T{};
    }
};
template <typename T, typename... Fields>
constexpr size_t AggregateFieldCount() {
    if constexpr (requires { T{Fields{}..., AnyField{}}; }) {
        return AggregateFieldCount<T, Fields..., AnyField>();
    } else {
        return sizeof...(Fields);
    }
}
// 필드를 더하고 표에 빠뜨리면 컴파일이 멈춘다. 항목끼리 같은 필드를 가리키지 않는지는 테스트가 본다
static_assert(AggregateFieldCount<PracticeSettings>() == std::size(kVars), "PracticeSettings 필드가 DevVars.cpp 표와 맞지 않는다");

std::string_view Trim(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    const size_t last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

// 다시 읽어 같은 float 가 되는 가장 짧은 %g 표기(TuningData 의 FormatTuningValue 와 같은 규칙, 소수점은 붙이지 않는다)
std::string FormatFloat(float value) {
    char buf[64];
    for (const int precision : {6, 7, 8, 9}) {
        std::snprintf(buf, sizeof(buf), "%.*g", precision, static_cast<double>(value));
        if (static_cast<float>(std::strtod(buf, nullptr)) == value) {
            break;
        }
    }
    return buf;
}

std::string BoundText(const DevVar& var, double bound) {
    return var.kind == DevVarKind::Float ? FormatFloat(static_cast<float>(bound)) : std::to_string(static_cast<int>(bound));
}

std::string RangeText(const DevVar& var) {
    return BoundText(var, var.min) + ".." + BoundText(var, var.max);
}

// 정수 리터럴 전체가 int 에 들면 true
bool ParseInt(std::string_view text, int& out) {
    const char* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return !text.empty() && ec == std::errc{} && ptr == end;
}

// 유한한 십진수 전체를 읽으면 true. 부동소수 from_chars 는 웹·안드로이드 툴체인 지원이 불확실해 strtod 로 읽는다.
// strtod 가 받는 앞 공백·16진수·inf·nan 은 미리 막는다(부호, 숫자, 소수점, 지수만 허용)
bool ParseFloat(std::string_view text, float& out) {
    if (text.empty() || text.find_first_not_of("+-.0123456789eE") != std::string_view::npos) {
        return false;
    }
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(value)) {
        return false;
    }
    out = static_cast<float>(value);
    return std::isfinite(out);
}

}  // namespace

std::span<const DevVar> DevVars() {
    return kVars;
}

const DevVar* FindDevVar(std::string_view name) {
    for (const DevVar& var : kVars) {
        if (name == var.name) {
            return &var;
        }
    }
    return nullptr;
}

bool SetDevVar(PracticeSettings& settings, std::string_view name, std::string_view value, std::string& error) {
    const DevVar* var = FindDevVar(name);
    if (var == nullptr) {
        error = "모르는 변수 '" + std::string(name) + "' 이다";
        return false;
    }
    const std::string at = std::string(var->name) + ": ";
    switch (var->kind) {
        case DevVarKind::Bool:
            if (value == "true" || value == "1") {
                settings.*var->boolMember = true;
                return true;
            }
            if (value == "false" || value == "0") {
                settings.*var->boolMember = false;
                return true;
            }
            error = at + "'" + std::string(value) + "' 은 true·false·1·0 이 아니다";
            return false;
        case DevVarKind::Int: {
            int v = 0;
            if (!ParseInt(value, v)) {
                error = at + "'" + std::string(value) + "' 은 정수가 아니다";
                return false;
            }
            if (v < var->min || v > var->max) {
                error = at + std::to_string(v) + " 은 범위 " + RangeText(*var) + " 밖이다";
                return false;
            }
            settings.*var->intMember = v;
            return true;
        }
        case DevVarKind::Float: {
            float v = 0.0f;
            if (!ParseFloat(value, v)) {
                error = at + "'" + std::string(value) + "' 은 숫자가 아니다";
                return false;
            }
            if (static_cast<double>(v) < var->min || static_cast<double>(v) > var->max) {
                error = at + FormatFloat(v) + " 은 범위 " + RangeText(*var) + " 밖이다";
                return false;
            }
            settings.*var->floatMember = v;
            return true;
        }
        case DevVarKind::Enum: {
            std::string names;
            for (int i = 0; i < var->enumCount; ++i) {
                if (value == var->enumName(i)) {
                    var->setEnum(settings, i);
                    return true;
                }
                names += (i > 0 ? "·" : "") + std::string(var->enumName(i));
            }
            error = at + "'" + std::string(value) + "' 은 " + names + " 가운데 하나가 아니다";
            return false;
        }
    }
    error = at + "모르는 종류다";
    return false;
}

std::string FormatDevVar(const PracticeSettings& settings, const DevVar& var) {
    switch (var.kind) {
        case DevVarKind::Bool:
            return settings.*var.boolMember ? "true" : "false";
        case DevVarKind::Int:
            return std::to_string(settings.*var.intMember);
        case DevVarKind::Float:
            return FormatFloat(settings.*var.floatMember);
        case DevVarKind::Enum:
            return var.enumName(var.getEnum(settings));
    }
    return {};
}

bool ApplyDevAssignment(std::string_view assignment, PracticeSettings& settings, std::string& error) {
    const size_t eq = assignment.find('=');
    if (eq == std::string_view::npos) {
        error = "'이름 = 값' 꼴이 아니다";
        return false;
    }
    return SetDevVar(settings, Trim(assignment.substr(0, eq)), Trim(assignment.substr(eq + 1)), error);
}

bool ApplyDevConfig(std::string_view text, PracticeSettings& settings, std::vector<std::string>& errors) {
    constexpr std::string_view kBom = "\xEF\xBB\xBF";
    if (text.substr(0, kBom.size()) == kBom) {
        text.remove_prefix(kBom.size());
    }
    const size_t before = errors.size();
    int lineNo = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t newline = text.find('\n', pos);
        if (newline == std::string_view::npos) {
            newline = text.size();
        }
        std::string_view line = text.substr(pos, newline - pos);
        pos = newline + 1;
        ++lineNo;
        if (const size_t hash = line.find('#'); hash != std::string_view::npos) {
            line = line.substr(0, hash);
        }
        if (Trim(line).empty()) {
            continue;
        }
        std::string error;
        if (!ApplyDevAssignment(line, settings, error)) {
            errors.push_back(std::to_string(lineNo) + "번째 줄: " + error);
        }
    }
    return errors.size() == before;
}

}  // namespace loomzero
#endif  // LOOM_DEV
