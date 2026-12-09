#include "TuningData.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <vector>

#include "Loom/Json.h"

namespace loomzero {
namespace {

using loom::JsonReader;
using loom::JsonValue;

constexpr float kIntDragSpeed = 0.2f;

constexpr TuningField FloatField(const char* name, float Tuning::* member, float dragSpeed, double min = 0.0) {
    return {name, TuningKind::Float, member, nullptr, nullptr, min, dragSpeed};
}
constexpr TuningField IntField(const char* name, int Tuning::* member, int min = 0) {
    return {name, TuningKind::Int, nullptr, member, nullptr, static_cast<double>(min), kIntDragSpeed};
}
constexpr TuningField BoolField(const char* name, bool Tuning::* member) {
    return {name, TuningKind::Bool, nullptr, nullptr, member, 0.0, 0.0f};
}

constexpr TuningField kMovement[] = {
    FloatField("gravity", &Tuning::gravity, 5.0f),
    FloatField("maxFallSpeed", &Tuning::maxFallSpeed, 1.0f),
    FloatField("runSpeed", &Tuning::runSpeed, 0.5f),
    FloatField("jumpSpeed", &Tuning::jumpSpeed, 1.0f),
    FloatField("jumpCutSpeed", &Tuning::jumpCutSpeed, 1.0f),
};
constexpr TuningField kDash[] = {
    FloatField("dashSpeed", &Tuning::dashSpeed, 1.0f),
    IntField("dashTicks", &Tuning::dashTicks),
};
constexpr TuningField kWall[] = {
    FloatField("wallSlideSpeed", &Tuning::wallSlideSpeed, 1.0f),
    FloatField("wallJumpSpeed", &Tuning::wallJumpSpeed, 1.0f),
    IntField("wallKickTicks", &Tuning::wallKickTicks),
};
// 몸통·피격 상자가 0 이면 충돌과 피격이 성립하지 않으므로 크기는 1 이상이다(발 간격은 0 이 될 수 있다)
constexpr TuningField kSizes[] = {
    FloatField("playerWidth", &Tuning::playerWidth, 0.25f, 1.0),
    FloatField("playerHeight", &Tuning::playerHeight, 0.25f, 1.0),
    FloatField("playerHurtWidth", &Tuning::playerHurtWidth, 0.25f, 1.0),
    FloatField("playerHurtHeight", &Tuning::playerHurtHeight, 0.25f, 1.0),
    FloatField("playerHurtFootGap", &Tuning::playerHurtFootGap, 0.25f),
    FloatField("mobWidth", &Tuning::mobWidth, 0.25f, 1.0),
    FloatField("mobHeight", &Tuning::mobHeight, 0.25f, 1.0),
};
constexpr TuningField kCulling[] = {
    FloatField("cullMargin", &Tuning::cullMargin, 1.0f),
    FloatField("cullMarginY", &Tuning::cullMarginY, 1.0f),
};
constexpr TuningField kCamera[] = {
    FloatField("cameraLead", &Tuning::cameraLead, 1.0f),
    FloatField("cameraLeadSpeed", &Tuning::cameraLeadSpeed, 1.0f),
    FloatField("cameraLeadMinSpeed", &Tuning::cameraLeadMinSpeed, 1.0f),
    IntField("cameraLeadTurnTicks", &Tuning::cameraLeadTurnTicks),
    IntField("cameraLockBlendTicks", &Tuning::cameraLockBlendTicks),
};
// 문 열림·스크롤 진행도를 이 틱 수로 나누므로 1 이상이다
constexpr TuningField kDoors[] = {
    IntField("doorTicks", &Tuning::doorTicks, 1),
    IntField("scrollTicks", &Tuning::scrollTicks, 1),
};
// 샷이 0 발이면 쏠 수 없으므로 maxShots 는 1 이상이다. 발사 간격이 0 이면 매 틱 쏠 수 있어 초당 피해 상한이 없으므로 shotFireInterval 도 1 이상이다
constexpr TuningField kShots[] = {
    FloatField("shotSpeed", &Tuning::shotSpeed, 1.0f),
    FloatField("busterHeight", &Tuning::busterHeight, 0.25f),
    IntField("maxShots", &Tuning::maxShots, 1),
    IntField("shotFireInterval", &Tuning::shotFireInterval, 1),
    FloatField("shotRadius", &Tuning::shotRadius, 0.1f),
    IntField("shotDamage", &Tuning::shotDamage),
    FloatField("chargedShotRadius", &Tuning::chargedShotRadius, 0.1f),
    IntField("chargedShotDamage", &Tuning::chargedShotDamage),
    FloatField("enemyShotRadius", &Tuning::enemyShotRadius, 0.1f),
};
constexpr TuningField kJustDash[] = {
    IntField("justDashWindowTicks", &Tuning::justDashWindowTicks),
    IntField("justDashCooldownTicks", &Tuning::justDashCooldownTicks),
    IntField("justDashInvulnTicks", &Tuning::justDashInvulnTicks),
    IntField("justDashHitstopTicks", &Tuning::justDashHitstopTicks),
};
constexpr TuningField kMarkBurst[] = {
    IntField("markTicks", &Tuning::markTicks),
    IntField("markHoldTicks", &Tuning::markHoldTicks),
    IntField("markBurstDamage", &Tuning::markBurstDamage),
    IntField("markBurstHitstopTicks", &Tuning::markBurstHitstopTicks),
};
// 브레이크가 0 틱이면 게이지가 빈 채로 남으므로 breakTicks 는 1 이상이다
constexpr TuningField kBoss[] = {
    IntField("poiseComboFinish", &Tuning::poiseComboFinish),
    IntField("poiseMarkBurst", &Tuning::poiseMarkBurst),
    IntField("breakTicks", &Tuning::breakTicks, 1),
    IntField("breakWarnTicks", &Tuning::breakWarnTicks),
    IntField("punishWarnTicks", &Tuning::punishWarnTicks),
};
constexpr TuningField kEffects[] = {
    IntField("hitFlashTicks", &Tuning::hitFlashTicks),
    IntField("explosionTicks", &Tuning::explosionTicks),
    IntField("muzzleFlashTicks", &Tuning::muzzleFlashTicks),
    IntField("hitSparkTicks", &Tuning::hitSparkTicks),
    IntField("dodgeGhostTicks", &Tuning::dodgeGhostTicks),
    IntField("guardFlashTicks", &Tuning::guardFlashTicks),
};
constexpr TuningField kDust[] = {
    IntField("dustTicks", &Tuning::dustTicks),
    IntField("dashDustInterval", &Tuning::dashDustInterval),
    IntField("wallSlideDustInterval", &Tuning::wallSlideDustInterval),
    FloatField("landDustSpeed", &Tuning::landDustSpeed, 1.0f),
};
// saberHitstopDamagePerTick 은 베기 피해를 나누는 수라 1 이상이다
constexpr TuningField kHitstop[] = {
    IntField("saberHitstopTicks", &Tuning::saberHitstopTicks),
    IntField("saberHitstopDamagePerTick", &Tuning::saberHitstopDamagePerTick, 1),
    IntField("chargedShotHitstopTicks", &Tuning::chargedShotHitstopTicks),
    IntField("hurtHitstopTicks", &Tuning::hurtHitstopTicks),
    IntField("bossDefeatHitstopTicks", &Tuning::bossDefeatHitstopTicks),
};
constexpr TuningField kShake[] = {
    FloatField("shakeLightPx", &Tuning::shakeLightPx, 0.1f),
    IntField("shakeLightTicks", &Tuning::shakeLightTicks),
    FloatField("shakeMediumPx", &Tuning::shakeMediumPx, 0.1f),
    IntField("shakeMediumTicks", &Tuning::shakeMediumTicks),
    FloatField("shakeHeavyPx", &Tuning::shakeHeavyPx, 0.1f),
    IntField("shakeHeavyTicks", &Tuning::shakeHeavyTicks),
};
// 최대 체력이 0 이면 시작하자마자 쓰러지므로 playerMaxHp 는 1 이상이다. 쓰러짐은 deadTicks > 0 으로 나타내므로 respawnTicks 도 1 이상이다
constexpr TuningField kPlayer[] = {
    IntField("playerMaxHp", &Tuning::playerMaxHp, 1),
    FloatField("hurtKnockSpeed", &Tuning::hurtKnockSpeed, 1.0f),
    FloatField("hurtLiftSpeed", &Tuning::hurtLiftSpeed, 1.0f),
    IntField("hurtTicks", &Tuning::hurtTicks),
    IntField("invulnTicks", &Tuning::invulnTicks),
    FloatField("hurtAberrationPx", &Tuning::hurtAberrationPx, 0.1f),
    IntField("hurtAberrationTicks", &Tuning::hurtAberrationTicks),
    IntField("respawnTicks", &Tuning::respawnTicks, 1),
};
constexpr TuningField kFeatures[] = {
    BoolField("justDash", &Tuning::justDash),
    BoolField("markBurst", &Tuning::markBurst),
};

constexpr TuningField kGuard[] = {
    FloatField("guardPushSpeed", &Tuning::guardPushSpeed, 1.0f),
    IntField("guardPushTicks", &Tuning::guardPushTicks),
    IntField("chargedGuardPushTicks", &Tuning::chargedGuardPushTicks),
};

constexpr TuningGroup kGroups[] = {
    {"movement", kMovement},
    {"dash", kDash},
    {"wall", kWall},
    {"sizes", kSizes},
    {"culling", kCulling},
    {"camera", kCamera},
    {"doors", kDoors},
    {"shots", kShots},
    {"guard", kGuard},
    {"justDash", kJustDash},
    {"markBurst", kMarkBurst},
    {"boss", kBoss},
    {"effects", kEffects},
    {"dust", kDust},
    {"hitstop", kHitstop},
    {"shake", kShake},
    {"player", kPlayer},
    {"features", kFeatures},
};

// 표가 Tuning 의 필드를 모두 덮는지 크기로 본다. float·int 필드가 표에 빠지면 크기가 모자라 컴파일이 멈춘다
// (bool 하나쯤은 구조체 끝 채움에 묻힐 수 있어 이 검사로는 다 가려내지 못한다)
constexpr size_t TableBytes() {
    size_t bytes = 0;
    for (const TuningGroup& group : kGroups) {
        for (const TuningField& field : group.fields) {
            bytes += field.kind == TuningKind::Float ? sizeof(float) : field.kind == TuningKind::Int ? sizeof(int) : sizeof(bool);
        }
    }
    return (bytes + alignof(Tuning) - 1) / alignof(Tuning) * alignof(Tuning);
}
static_assert(TableBytes() == sizeof(Tuning), "Tuning 필드가 TuningData.cpp 표와 맞지 않는다");

// 마지막으로 LoadTuning 이 읽은 값
Tuning gLoadedTuning{};

// 다시 읽어 같은 float 가 되는 가장 짧은 %g 표기. 로더(ParseJson)는 숫자를 double 로 읽어 float 로 바꾸므로 같은 길로 되읽어 본다.
// float 는 6자리까지 늘 정확하므로 6자리부터 늘리고, 9자리로도 안 되면 double 로 정확한 17자리를 쓴다.
// std::to_chars 부동소수는 웹·안드로이드 툴체인 지원이 불확실해 쓰지 않는다
std::string FormatFloat(float value) {
    char buf[64];
    for (const int precision : {6, 7, 8, 9, 17}) {
        std::snprintf(buf, sizeof(buf), "%.*g", precision, static_cast<double>(value));
        if (static_cast<float>(std::strtod(buf, nullptr)) == value) {
            break;
        }
    }
    std::string text = buf;
    if (text.find_first_of(".e") == std::string::npos) {
        text += ".0";
    }
    return text;
}

const TuningField* FindField(const TuningGroup& group, std::string_view name) {
    for (const TuningField& field : group.fields) {
        if (name == field.name) {
            return &field;
        }
    }
    return nullptr;
}

const TuningGroup* FindGroup(std::string_view name) {
    for (const TuningGroup& group : kGroups) {
        if (name == group.name) {
            return &group;
        }
    }
    return nullptr;
}

// obj 멤버 중 known 이 모르는 이름이나 앞에 나온 이름이 있으면 그 자리(path.이름)로 실패한다
template <typename Known>
bool CheckMemberNames(JsonReader& r, const JsonValue& obj, std::string_view path, std::string_view unknownReason, Known&& known) {
    const std::vector<JsonValue::Member>& members = obj.Members();
    for (size_t i = 0; i < members.size(); ++i) {
        const std::string& key = members[i].first;
        if (!known(key)) {
            return r.Fail(JsonReader::Child(path, key), unknownReason);
        }
        for (size_t j = 0; j < i; ++j) {
            if (members[j].first == key) {
                return r.Fail(JsonReader::Child(path, key), "두 번 나온다");
            }
        }
    }
    return true;
}

std::string MinText(const TuningField& field) {
    return field.kind == TuningKind::Int ? std::to_string(static_cast<int>(field.min)) : FormatFloat(static_cast<float>(field.min));
}

// 묶음 객체 하나의 필드를 표대로 next 에 읽는다
bool ReadGroup(JsonReader& r, const TuningGroup& group, const JsonValue& obj, Tuning& next) {
    if (!CheckMemberNames(r, obj, group.name, "모르는 필드다", [&group](std::string_view key) { return FindField(group, key) != nullptr; })) {
        return false;
    }
    for (const TuningField& field : group.fields) {
        const JsonValue* value = r.Require(obj, field.name, group.name);
        if (value == nullptr) {
            return false;
        }
        const std::string at = JsonReader::Child(group.name, field.name);
        switch (field.kind) {
            case TuningKind::Float: {
                float v = 0.0f;
                if (!r.GetFloat(*value, at, v)) {
                    return false;
                }
                if (static_cast<double>(v) < field.min) {
                    return r.Fail(at, "최솟값 " + MinText(field) + " 보다 작다");
                }
                next.*field.floatMember = v;
                break;
            }
            case TuningKind::Int: {
                int v = 0;
                if (!r.GetInt(*value, at, v)) {
                    return false;
                }
                if (static_cast<double>(v) < field.min) {
                    return r.Fail(at, "최솟값 " + MinText(field) + " 보다 작다");
                }
                next.*field.intMember = v;
                break;
            }
            case TuningKind::Bool: {
                bool v = false;
                if (!r.GetBool(*value, at, v)) {
                    return false;
                }
                next.*field.boolMember = v;
                break;
            }
        }
    }
    return true;
}

}  // namespace

std::span<const TuningGroup> TuningGroups() {
    return kGroups;
}

bool TuningFieldEqual(const TuningField& field, const Tuning& a, const Tuning& b) {
    switch (field.kind) {
        case TuningKind::Float:
            return a.*field.floatMember == b.*field.floatMember;
        case TuningKind::Int:
            return a.*field.intMember == b.*field.intMember;
        case TuningKind::Bool:
            return a.*field.boolMember == b.*field.boolMember;
    }
    return false;
}

std::string FormatTuningValue(const TuningField& field, const Tuning& tuning) {
    switch (field.kind) {
        case TuningKind::Float:
            return FormatFloat(tuning.*field.floatMember);
        case TuningKind::Int:
            return std::to_string(tuning.*field.intMember);
        case TuningKind::Bool:
            return tuning.*field.boolMember ? "true" : "false";
    }
    return {};
}

// 묶음 이름 검사 → 묶음마다 필드 이름 검사 → 필드 값 순서로 읽고, 처음 걸린 것 하나만 알린다
bool ParseTuning(std::string_view json, Tuning& out, std::string& error) {
    JsonValue root;
    std::string parseError;
    if (!loom::ParseJson(json, root, parseError)) {
        error = parseError;
        return false;
    }
    JsonReader r;
    if (!root.IsObject()) {
        error = "최상위가 객체가 아니다";
        return false;
    }
    Tuning next{};
    bool ok = CheckMemberNames(r, root, "", "모르는 묶음이다", [](std::string_view key) { return FindGroup(key) != nullptr; });
    for (const TuningGroup& group : kGroups) {
        if (!ok) {
            break;
        }
        const JsonValue* obj = r.RequireObject(root, group.name, "");
        ok = obj != nullptr && ReadGroup(r, group, *obj, next);
    }
    if (!ok) {
        error = r.Error();
        return false;
    }
    out = next;
    return true;
}

std::string FormatTuning(const Tuning& tuning) {
    std::string out = "{\n";
    for (size_t g = 0; g < std::size(kGroups); ++g) {
        const TuningGroup& group = kGroups[g];
        out.append("  \"").append(group.name).append("\": {\n");
        for (size_t f = 0; f < group.fields.size(); ++f) {
            const TuningField& field = group.fields[f];
            out.append("    \"").append(field.name).append("\": ").append(FormatTuningValue(field, tuning));
            out.append(f + 1 < group.fields.size() ? ",\n" : "\n");
        }
        out.append(g + 1 < std::size(kGroups) ? "  },\n" : "  }\n");
    }
    out.append("}\n");
    return out;
}

bool LoadTuning(const std::filesystem::path& dataDir, std::string& error, loom::FolderReader read) {
    std::vector<loom::FolderFile> files;
    if (!read(dataDir, ".json", "데이터", files, error)) {
        return false;
    }
    for (const loom::FolderFile& file : files) {
        if (file.name != kTuningFile) {
            continue;
        }
        Tuning next{};
        std::string parseError;
        if (!ParseTuning(file.text, next, parseError)) {
            error = std::string(kTuningFile) + ": " + parseError;
            return false;
        }
        gLoadedTuning = next;
        MutableTuning() = next;
        return true;
    }
    error = std::string(kTuningFile) + " 이 없다";
    return false;
}

const Tuning& LoadedTuning() {
    return gLoadedTuning;
}

}  // namespace loomzero
