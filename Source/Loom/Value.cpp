#include "Loom/Value.h"

#include <format>

namespace loom {

const std::string* StringPool::Intern(std::string_view text) {
    auto found = index_.find(text);
    if (found != index_.end()) {
        return found->second;
    }
    const std::string* stored = &storage_.emplace_back(text);
    index_.emplace(*stored, stored);  // 키도 저장된 문자열을 가리킨다
    return stored;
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
        default: return false;
    }
}

}  // namespace loom
