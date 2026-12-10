#include "Loom/Value.h"

#include <cmath>
#include <format>

namespace loom {

// 빈 슬롯이 있으면 재사용하고, 없으면 새 슬롯을 추가한다. 1-based 인덱스를 돌려준다
StringId StringPool::Insert(std::string_view text, bool pinned) {
    uint32_t id = 0;
    if (!freeList_.empty()) {
        id = freeList_.back();
        freeList_.pop_back();
        Slot& slot = slots_[id - 1];
        slot.text.assign(text);
        slot.alive = true;
        slot.pinned = pinned;
        slot.marked = false;
    } else {
        id = static_cast<uint32_t>(slots_.size() + 1);
        slots_.push_back({std::string(text), true, pinned, false});
    }
    index_.emplace(std::string_view(slots_[id - 1].text), id);
    totalCount_++;
    if (!pinned) {
        dynamicCount_++;
    }
    return StringId{id};
}

// 컴파일 타임/고정 문자열 등록. 이미 동적 문자열로 존재하면 pinned로 승격해 GC 대상에서 제외한다
StringId StringPool::Intern(std::string_view text) {
    auto found = index_.find(text);
    if (found != index_.end()) {
        uint32_t id = found->second;
        Slot& slot = slots_[id - 1];
        if (!slot.pinned) {
            slot.pinned = true;
            slot.marked = false;
            dynamicCount_--;
        }
        return StringId{id};
    }
    return Insert(text, true);
}

// 런타임에 생성된 동적 문자열 등록. Mark/Sweep GC 대상이다
StringId StringPool::InternDynamic(std::string_view text) {
    auto found = index_.find(text);
    if (found != index_.end()) {
        return StringId{found->second};
    }
    return Insert(text, false);
}

bool StringPool::IsValid(StringId id) const {
    return id.index != 0 && id.index <= slots_.size() && slots_[id.index - 1].alive;
}

std::string_view StringPool::Get(StringId id) const {
    if (!IsValid(id)) {
        return {};
    }
    return slots_[id.index - 1].text;
}

const std::string& StringPool::GetString(StringId id) const {
    static const std::string kEmpty;
    if (!IsValid(id)) {
        return kEmpty;
    }
    return slots_[id.index - 1].text;
}

void StringPool::Mark(StringId id) {
    if (IsValid(id) && !slots_[id.index - 1].pinned) {
        slots_[id.index - 1].marked = true;
    }
}

void StringPool::MarkValue(const Value& value) {
    if (value.type == ValueType::String) {
        Mark(value.stringId);
    }
}

// 마크되지 않은 동적 문자열을 회수해 freeList_에 되돌린다
size_t StringPool::Sweep() {
    size_t freed = 0;
    for (size_t i = 0; i < slots_.size(); i++) {
        Slot& slot = slots_[i];
        if (!slot.alive || slot.pinned) {
            continue;
        }
        if (slot.marked) {
            slot.marked = false;
            continue;
        }
        index_.erase(slot.text);
        slot.text.clear();
        slot.alive = false;
        freeList_.push_back(static_cast<uint32_t>(i + 1));
        dynamicCount_--;
        totalCount_--;
        freed++;
    }
    return freed;
}

const char* TypeName(ValueType type) {
    switch (type) {
        case ValueType::Nil: return "nil";
        case ValueType::Bool: return "bool";
        case ValueType::Int: return "int";
        case ValueType::Float: return "float";
        case ValueType::String: return "string";
        case ValueType::Handle: return "object";
        case ValueType::Vec2: return "vec2";
        case ValueType::Vec3: return "vec3";
        case ValueType::Vec4: return "vec4";
        case ValueType::Quat: return "quat";
        case ValueType::Color: return "color";
    }
    return "?";
}

std::string FormatFloat(double value) {
    std::string text = std::format("{}", value);
    if (std::isfinite(value) && text.find_first_of(".eE") == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string FormatFloat(float value) {
    std::string text = std::format("{}", value);
    if (std::isfinite(value) && text.find_first_of(".eE") == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string QuoteString(std::string_view value) {
    std::string out = "\"";
    for (char c : value) {
        switch (c) {
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            default: out += c; break;
        }
    }
    return out + "\"";
}

std::string ToDisplayString(const Value& value, const StringPool& strings) {
    switch (value.type) {
        case ValueType::Nil: return "nil";
        case ValueType::Bool: return value.boolean ? "true" : "false";
        case ValueType::Int: return std::to_string(value.integer);
        case ValueType::Float: return FormatFloat(value.number);
        case ValueType::String: return strings.GetString(value.stringId);
        case ValueType::Handle:
            return value.handle.IsValid() ? std::format("#{}:{}", value.handle.id, value.handle.generation) : "nil";
        case ValueType::Vec2:
            return std::format("({}, {})", FormatFloat(value.vec2.x), FormatFloat(value.vec2.y));
        case ValueType::Vec3:
            return std::format("({}, {}, {})", FormatFloat(value.vec3.x), FormatFloat(value.vec3.y),
                               FormatFloat(value.vec3.z));
        case ValueType::Vec4:
            return std::format("({}, {}, {}, {})", FormatFloat(value.vec4.x), FormatFloat(value.vec4.y),
                               FormatFloat(value.vec4.z), FormatFloat(value.vec4.w));
        case ValueType::Quat:
            return std::format("({}, {}, {}, {})", FormatFloat(value.quat.x), FormatFloat(value.quat.y),
                               FormatFloat(value.quat.z), FormatFloat(value.quat.w));
        case ValueType::Color:
            return std::format("({}, {}, {}, {})", FormatFloat(value.color.r), FormatFloat(value.color.g),
                               FormatFloat(value.color.b), FormatFloat(value.color.a));
    }
    return "?";
}

std::string Repr(const Value& value, const StringPool& strings) {
    return value.type == ValueType::String ? QuoteString(strings.Get(value.stringId)) : ToDisplayString(value, strings);
}

namespace {

// int 와 실수를 정확히 견준다. double 로 바꿔 견주면 2^53 을 넘는 int 가 이웃한 수와 같아진다.
// 실수가 정수가 아니거나 int64 범위 밖(NaN 포함)이면 같을 수 없다
bool IntEqualsFloat(int64_t i, double d) {
    if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0) || std::trunc(d) != d) {
        return false;
    }
    return static_cast<int64_t>(d) == i;
}

}  // namespace

bool ValuesEqualSlow(const Value& a, const Value& b) {
    if (a.IsNumber() && b.IsNumber()) {
        if (a.type == ValueType::Int && b.type == ValueType::Int) {
            return a.integer == b.integer;
        }
        if (a.type == ValueType::Int) {
            return IntEqualsFloat(a.integer, b.number);
        }
        if (b.type == ValueType::Int) {
            return IntEqualsFloat(b.integer, a.number);
        }
        return a.number == b.number;
    }
    if (a.type == ValueType::Handle && b.type == ValueType::Nil) {
        return !a.handle.IsValid();
    }
    if (a.type == ValueType::Nil && b.type == ValueType::Handle) {
        return !b.handle.IsValid();
    }
    if (a.type != b.type) {
        return false;
    }
    switch (a.type) {
        case ValueType::Nil: return true;
        case ValueType::Bool: return a.boolean == b.boolean;
        case ValueType::String: return a.stringId == b.stringId;
        case ValueType::Handle: return a.handle == b.handle;
        case ValueType::Vec2: return a.vec2 == b.vec2;
        case ValueType::Vec3: return a.vec3 == b.vec3;
        case ValueType::Vec4: return a.vec4 == b.vec4;
        case ValueType::Quat: return a.quat == b.quat;
        case ValueType::Color: return a.color == b.color;
        default: return false;
    }
}

}  // namespace loom
