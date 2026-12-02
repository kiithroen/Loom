#include "Loom/Value.h"

#include <format>

namespace loom {

const std::string* StringPool::Intern(std::string_view text) {
    auto found = index_.find(text);
    if (found != index_.end()) {
        Entry* entry = found->second;
        if (!entry->pinned) {
            entry->pinned = true;
            entry->marked = false;
            byPtr_.erase(&entry->text);
            dynamicCount_--;
        }
        return &entry->text;
    }
    entries_.push_back({std::string(text), true, false});
    Entry* entry = &entries_.back();
    index_.emplace(entry->text, entry);
    return &entry->text;
}

const std::string* StringPool::InternDynamic(std::string_view text) {
    auto found = index_.find(text);
    if (found != index_.end()) {
        return &found->second->text;
    }
    entries_.push_back({std::string(text), false, false});
    Entry* entry = &entries_.back();
    index_.emplace(entry->text, entry);
    byPtr_.emplace(&entry->text, entry);
    dynamicCount_++;
    return &entry->text;
}

void StringPool::Mark(const std::string* ptr) {
    if (!ptr) {
        return;
    }
    auto found = byPtr_.find(ptr);
    if (found != byPtr_.end()) {
        found->second->marked = true;
    }
}

void StringPool::MarkValue(const Value& value) {
    if (value.type == ValueType::String) {
        Mark(value.string);
    }
}

size_t StringPool::Sweep() {
    size_t freed = 0;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->pinned) {
            ++it;
            continue;
        }
        if (it->marked) {
            it->marked = false;
            ++it;
            continue;
        }
        index_.erase(it->text);
        byPtr_.erase(&it->text);
        it = entries_.erase(it);
        dynamicCount_--;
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
    if (text.find_first_of(".eEn") == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string FormatFloat(float value) {
    std::string text = std::format("{}", value);
    if (text.find_first_of(".eEn") == std::string::npos) {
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

std::string ToDisplayString(const Value& value) {
    switch (value.type) {
        case ValueType::Nil: return "nil";
        case ValueType::Bool: return value.boolean ? "true" : "false";
        case ValueType::Int: return std::to_string(value.integer);
        case ValueType::Float: return FormatFloat(value.number);
        case ValueType::String: return *value.string;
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

std::string Repr(const Value& value) {
    return value.type == ValueType::String ? QuoteString(*value.string) : ToDisplayString(value);
}

bool ValuesEqual(const Value& a, const Value& b) {
    if (a.IsNumber() && b.IsNumber()) {
        if (a.type == ValueType::Int && b.type == ValueType::Int) {
            return a.integer == b.integer;
        }
        return a.AsDouble() == b.AsDouble();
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
        case ValueType::String: return a.string == b.string;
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
