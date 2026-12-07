#pragma once

// 언어 서버가 내보내는 JSON 을 문자열 조각으로 짓는 도우미. 조각은 이미 완성된 JSON 텍스트이고,
// JObj·JArr 가 조각을 이어 붙인다(DOM 을 만들지 않는다). 읽기는 Loom/Json.h 의 ParseJson 을 쓴다

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loom::lsp {

// JSON 문자열 리터럴(따옴표 포함). 제어 문자와 따옴표·역슬래시를 이스케이프하고 UTF-8 은 그대로 둔다
inline std::string JStr(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    static const char* hex = "0123456789abcdef";
                    out += "\\u00";
                    out += hex[c >> 4];
                    out += hex[c & 15];
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
    return out;
}

inline std::string JNum(int64_t v) { return std::to_string(v); }
inline std::string JBool(bool v) { return v ? "true" : "false"; }
inline std::string JNull() { return "null"; }

// {"키": 조각, ...}. 값이 빈 문자열인 멤버는 뺀다(선택 멤버를 조건부로 넣을 때 쓴다)
inline std::string JObj(std::initializer_list<std::pair<std::string_view, std::string>> members) {
    std::string out = "{";
    bool first = true;
    for (const auto& [key, value] : members) {
        if (value.empty()) {
            continue;
        }
        if (!first) {
            out += ',';
        }
        first = false;
        out += JStr(key);
        out += ':';
        out += value;
    }
    out += '}';
    return out;
}

// 키를 실행 중에 정하는 객체(WorkspaceEdit 의 uri → 편집 목록)
inline std::string JObjDynamic(const std::vector<std::pair<std::string, std::string>>& members) {
    std::string out = "{";
    for (size_t i = 0; i < members.size(); i++) {
        if (i > 0) {
            out += ',';
        }
        out += JStr(members[i].first);
        out += ':';
        out += members[i].second;
    }
    out += '}';
    return out;
}

inline std::string JArr(const std::vector<std::string>& items) {
    std::string out = "[";
    for (size_t i = 0; i < items.size(); i++) {
        if (i > 0) {
            out += ',';
        }
        out += items[i];
    }
    out += ']';
    return out;
}

}  // namespace loom::lsp
