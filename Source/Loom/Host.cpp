#include "Loom/Host.h"

#include <cctype>
#include <charconv>
#include <cstdio>
#include <format>

#include "Loom/Builtins.h"
#include "Loom/Opcode.h"

namespace loom {

// 호스트 함수·속성·object 멤버 등록. 규칙: 멈출 수 있는 함수는 이름이 Wait 로 시작해야 하고(반대도 마찬가지),
// 속성은 인자 없이 값을 돌려주며 멈추지 않아야 한다. 이름 충돌과 Any 반환은 거부한다.
// 성공하면 등록 순번을 돌려주고, 이 순번이 바이트코드의 호스트 호출 번호가 된다
int Host::Add(HostFunction function, std::string* error) {
    auto fail = [&](std::string msg) -> int {
        if (error) {
            *error = std::move(msg);
        }
        return -1;
    };
    if (functions_.size() >= kMaxHostFunctions) {
        return fail("호스트 함수는 65536 개까지다");
    }
    if (function.objectMember && (function.params.empty() || function.params[0] != HostType::Object)) {
        return fail("object 멤버는 첫 인자가 Object 여야 한다: " + function.name);
    }
    if (function.variadic && (function.objectMember ? function.params.size() < 2 : function.params.empty())) {
        return fail("가변 인자 함수는 반복할 인자 타입이 있어야 한다: " + function.name);
    }
    if (function.returns == HostType::Any) {
        return fail("호스트 함수는 아무 값(Any)을 돌려줄 수 없다: " + function.name);
    }
    // 멈출 수 있는 함수는 이름으로 드러낸다. 스크립트를 읽는 사람이 어디서 트랙이 멈추는지 알 수 있게
    bool waitName = function.name.starts_with("Wait");
    if (function.waits && !waitName) {
        return fail("멈출 수 있는 호스트 함수는 이름이 Wait 로 시작해야 한다: " + function.name);
    }
    if (!function.waits && waitName) {
        return fail("Wait 로 시작하는 호스트 함수는 멈출 수 있어야 한다(waits): " + function.name);
    }
    if (function.property) {
        bool validParams = function.objectMember ? (function.params.size() == 1) : function.params.empty();
        if (!validParams || function.variadic || !function.returns || function.waits) {
            return fail("속성은 인자 없이 값을 돌려주고 멈추지 않아야 한다: " + function.name);
        }
    }
    if (!function.objectMember && IsBuiltinName(function.name)) {
        return fail("언어 내장 이름이라 호스트 함수 이름으로 쓸 수 없다: " + function.name);
    }
    if (function.objectMember ? FindObjectMember(function.name) : Find(function.name)) {
        return fail("같은 이름의 호스트 함수가 이미 있다: " + function.name);
    }
    if (!function.objectMember && FindEnum(function.name)) {
        return fail("같은 이름의 호스트 enum 이 이미 있다: " + function.name);
    }
    functions_.push_back(std::move(function));
    return static_cast<int>(functions_.size() - 1);
}

const HostFunction* Host::Find(std::string_view name) const {
    int index = IndexOf(name);
    return index < 0 ? nullptr : &functions_[index];
}

int Host::IndexOf(std::string_view name) const {
    for (size_t i = 0; i < functions_.size(); i++) {
        if (!functions_[i].objectMember && functions_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const HostFunction* Host::FindObjectMember(std::string_view name) const {
    int index = IndexOfObjectMember(name);
    return index < 0 ? nullptr : &functions_[index];
}

int Host::IndexOfObjectMember(std::string_view name) const {
    for (size_t i = 0; i < functions_.size(); i++) {
        if (functions_[i].objectMember && functions_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// 같은 이름의 일반 함수와 object 멤버는 서로 다른 이름 공간이다. object 멤버는 "object." 접두사로 표시한다
std::string Host::DisplayName(int index) const {
    const HostFunction& fn = functions_[index];
    return fn.objectMember ? "object." + fn.name : fn.name;
}

std::string Host::Signature(int index) const {
    const HostFunction& fn = functions_[index];
    std::string out = "(";
    for (size_t i = 0; i < fn.params.size(); i++) {
        if (i > 0) {
            out += ", ";
        }
        out += HostTypeName(fn.params[i]);
    }
    if (fn.variadic) {
        out += "...";
    }
    out += ")";
    if (fn.returns) {
        out += std::format(" -> {}", HostTypeName(*fn.returns));
    }
    if (fn.waits) {
        out += " waits";
    }
    if (fn.property) {
        out += " property";
    }
    if (fn.formatParam >= 0) {
        out += std::format(" format{}", fn.formatParam);
    }
    return out;
}

bool Host::AddEnum(HostEnum def, std::string* error) {
    auto fail = [&](std::string msg) -> bool {
        if (error) {
            *error = std::move(msg);
        }
        return false;
    };
    if (def.name.empty()) {
        return fail("호스트 enum 이름이 비어 있다");
    }
    if (def.members.empty()) {
        return fail("호스트 enum 멤버가 비어 있다: " + def.name);
    }
    if (IsBuiltinName(def.name)) {
        return fail("언어 내장 이름이라 호스트 enum 이름으로 쓸 수 없다: " + def.name);
    }
    if (Find(def.name)) {
        return fail("같은 이름의 호스트 함수가 이미 있다: " + def.name);
    }
    if (FindEnum(def.name)) {
        return fail("같은 이름의 호스트 enum 이 이미 있다: " + def.name);
    }
    for (size_t i = 0; i < def.members.size(); i++) {
        if (def.members[i].first.empty()) {
            return fail("호스트 enum 멤버 이름이 비어 있다: " + def.name);
        }
        for (size_t j = 0; j < i; j++) {
            if (def.members[j].first == def.members[i].first) {
                return fail("중복된 호스트 enum 멤버다: " + def.name + "." + def.members[i].first);
            }
        }
    }
    enums_.push_back(std::move(def));
    return true;
}

bool Host::Enum(std::string name, std::initializer_list<HostEnumMember> members, std::string* error) {
    HostEnum def;
    def.name = std::move(name);
    def.members.reserve(members.size());
    for (const HostEnumMember& m : members) {
        def.members.emplace_back(std::string(m.name), m.value);
    }
    return AddEnum(std::move(def), error);
}

const HostEnum* Host::FindEnum(std::string_view name) const {
    for (const HostEnum& e : enums_) {
        if (e.name == name) {
            return &e;
        }
    }
    return nullptr;
}

const char* HostTypeName(HostType type) {
    switch (type) {
        case HostType::Bool: return "bool";
        case HostType::Int: return "int";
        case HostType::Float: return "float";
        case HostType::String: return "string";
        case HostType::Object: return "object";
        case HostType::Vec2: return "vec2";
        case HostType::Vec3: return "vec3";
        case HostType::Vec4: return "vec4";
        case HostType::Quat: return "quat";
        case HostType::Color: return "color";
        case HostType::Any: return "아무 값";
    }
    return "?";
}

namespace {

const char* ManifestTypeName(HostType type) {
    switch (type) {
        case HostType::Bool: return "bool";
        case HostType::Int: return "int";
        case HostType::Float: return "float";
        case HostType::String: return "string";
        case HostType::Object: return "object";
        case HostType::Vec2: return "vec2";
        case HostType::Vec3: return "vec3";
        case HostType::Vec4: return "vec4";
        case HostType::Quat: return "quat";
        case HostType::Color: return "color";
        case HostType::Any: return "any";
    }
    return "any";
}

std::optional<HostType> ParseManifestType(std::string_view name) {
    if (name == "bool") return HostType::Bool;
    if (name == "int") return HostType::Int;
    if (name == "float") return HostType::Float;
    if (name == "string") return HostType::String;
    if (name == "object") return HostType::Object;
    if (name == "vec2") return HostType::Vec2;
    if (name == "vec3") return HostType::Vec3;
    if (name == "vec4") return HostType::Vec4;
    if (name == "quat") return HostType::Quat;
    if (name == "color") return HostType::Color;
    if (name == "any") return HostType::Any;
    return std::nullopt;
}

void AppendJsonString(std::string& out, std::string_view s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : src_(input) {}

    bool SkipWhitespace() {
        while (pos_ < src_.size() &&
               (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\n' || src_[pos_] == '\r')) {
            pos_++;
        }
        return pos_ < src_.size();
    }

    bool AtEnd() {
        SkipWhitespace();
        return pos_ >= src_.size();
    }

    char Peek() {
        SkipWhitespace();
        return pos_ < src_.size() ? src_[pos_] : '\0';
    }

    bool Consume(char expected, std::string& error) {
        SkipWhitespace();
        if (pos_ >= src_.size() || src_[pos_] != expected) {
            error = std::format("JSON 구문 오류: '{}' 가 필요하다 (위치 {})", expected, pos_);
            return false;
        }
        pos_++;
        return true;
    }

    bool ParseString(std::string& out, std::string& error) {
        if (!Consume('"', error)) {
            return false;
        }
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
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) {
                            error = "JSON \\u 이스케이프가 짧다";
                            return false;
                        }
                        unsigned int cp = 0;
                        auto [ptr, ec] = std::from_chars(src_.data() + pos_, src_.data() + pos_ + 4, cp, 16);
                        if (ec != std::errc() || ptr != src_.data() + pos_ + 4) {
                            error = "잘못된 JSON \\u 이스케이프다";
                            return false;
                        }
                        pos_ += 4;
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default:
                        error = std::format("알 수 없는 JSON 이스케이프: \\{}", esc);
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        error = "JSON 문자열이 닫히지 않았다";
        return false;
    }

    bool ParseInt64(int64_t& out, std::string& error) {
        SkipWhitespace();
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') {
            pos_++;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            error = std::format("JSON 정수가 필요하다 (위치 {})", start);
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            pos_++;
        }
        auto [ptr, ec] = std::from_chars(src_.data() + start, src_.data() + pos_, out);
        if (ec != std::errc() || ptr != src_.data() + pos_) {
            error = std::format("JSON 정수 범위를 벗어났다 (위치 {})", start);
            return false;
        }
        return true;
    }

    bool ParseBool(bool& out, std::string& error) {
        SkipWhitespace();
        if (src_.substr(pos_).starts_with("true")) {
            pos_ += 4;
            out = true;
            return true;
        }
        if (src_.substr(pos_).starts_with("false")) {
            pos_ += 5;
            out = false;
            return true;
        }
        error = std::format("JSON 불리언이 필요하다 (위치 {})", pos_);
        return false;
    }

    bool TryConsumeNull() {
        SkipWhitespace();
        if (src_.substr(pos_).starts_with("null")) {
            pos_ += 4;
            return true;
        }
        return false;
    }

    bool SkipValue(std::string& error) {
        char c = Peek();
        if (c == '"') {
            std::string tmp;
            return ParseString(tmp, error);
        }
        if (c == '{') {
            pos_++;
            if (Peek() == '}') {
                pos_++;
                return true;
            }
            while (true) {
                std::string key;
                if (!ParseString(key, error) || !Consume(':', error) || !SkipValue(error)) {
                    return false;
                }
                if (Peek() == ',') {
                    pos_++;
                    continue;
                }
                return Consume('}', error);
            }
        }
        if (c == '[') {
            pos_++;
            if (Peek() == ']') {
                pos_++;
                return true;
            }
            while (true) {
                if (!SkipValue(error)) {
                    return false;
                }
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
        if (TryConsumeNull()) {
            return true;
        }
        int64_t n = 0;
        return ParseInt64(n, error);
    }

    template <typename Fn>
    bool ParseObject(Fn&& onField, std::string& error) {
        if (!Consume('{', error)) {
            return false;
        }
        if (Peek() == '}') {
            pos_++;
            return true;
        }
        while (true) {
            std::string key;
            if (!ParseString(key, error) || !Consume(':', error)) {
                return false;
            }
            if (!onField(key, error)) {
                return false;
            }
            if (Peek() == ',') {
                pos_++;
                continue;
            }
            return Consume('}', error);
        }
    }

    template <typename Fn>
    bool ParseArray(Fn&& onElement, std::string& error) {
        if (!Consume('[', error)) {
            return false;
        }
        if (Peek() == ']') {
            pos_++;
            return true;
        }
        while (true) {
            if (!onElement(error)) {
                return false;
            }
            if (Peek() == ',') {
                pos_++;
                continue;
            }
            return Consume(']', error);
        }
    }

private:
    std::string_view src_;
    size_t pos_ = 0;
};

bool SameEnum(const HostEnum& a, const HostEnum& b) {
    return a.name == b.name && a.members == b.members;
}

// 매니페스트 비교용. 호스트 함수는 콜백을 제외한 시그니처만 같으면 같은 함수로 본다
bool SameFunctionSignature(const HostFunction& a, const HostFunction& b) {
    return a.name == b.name && a.params == b.params && a.variadic == b.variadic && a.returns == b.returns &&
           a.waits == b.waits && a.property == b.property && a.objectMember == b.objectMember &&
           a.formatParam == b.formatParam;
}

}  // namespace

// 호스트 시그니처(enum·함수)를 JSON 매니페스트로 내보낸다. 호스트 앱 없이 `loom check --host` 로 스크립트를 검증하는 용도다
std::string Host::ExportManifestJson() const {
    std::string out;
    out.reserve(2048);
    out += "{\n";
    out += "  \"version\": 1,\n";
    out += "  \"enums\": [";
    if (!enums_.empty()) {
        out += "\n";
        for (size_t i = 0; i < enums_.size(); i++) {
            const HostEnum& e = enums_[i];
            out += "    {\n";
            out += "      \"name\": ";
            AppendJsonString(out, e.name);
            out += ",\n";
            out += "      \"members\": {";
            for (size_t m = 0; m < e.members.size(); m++) {
                if (m > 0) {
                    out += ",";
                }
                out += " ";
                AppendJsonString(out, e.members[m].first);
                out += ": ";
                out += std::to_string(e.members[m].second);
            }
            out += " }\n";
            out += "    }";
            if (i + 1 < enums_.size()) {
                out += ",";
            }
            out += "\n";
        }
        out += "  ";
    }
    out += "],\n";

    out += "  \"functions\": [";
    if (!functions_.empty()) {
        out += "\n";
        for (size_t i = 0; i < functions_.size(); i++) {
            const HostFunction& fn = functions_[i];
            out += "    {\n";
            out += "      \"name\": ";
            AppendJsonString(out, fn.name);
            out += ",\n";
            out += "      \"params\": [";
            for (size_t p = 0; p < fn.params.size(); p++) {
                if (p > 0) {
                    out += ", ";
                }
                AppendJsonString(out, ManifestTypeName(fn.params[p]));
            }
            out += "],\n";
            out += std::format("      \"variadic\": {},\n", fn.variadic ? "true" : "false");
            out += "      \"returns\": ";
            if (fn.returns) {
                AppendJsonString(out, ManifestTypeName(*fn.returns));
            } else {
                out += "null";
            }
            out += ",\n";
            out += std::format("      \"waits\": {},\n", fn.waits ? "true" : "false");
            out += std::format("      \"property\": {},\n", fn.property ? "true" : "false");
            out += std::format("      \"objectMember\": {},\n", fn.objectMember ? "true" : "false");
            out += std::format("      \"formatParam\": {}\n", fn.formatParam);
            out += "    }";
            if (i + 1 < functions_.size()) {
                out += ",";
            }
            out += "\n";
        }
        out += "  ";
    }
    out += "]\n";
    out += "}\n";
    return out;
}

// 매니페스트를 읽어 호스트에 합친다. 이미 같은 이름이 있으면 시그니처가 같아야 하고, 새 항목의 콜백은 호출 시
// 오류를 돌려주는 자리표시자다. 임시 복사본에서 모두 검증한 뒤에만 바꿔 실패하면 원본을 보존한다
bool Host::ImportManifestJson(std::string_view json, std::string* error) {
    auto fail = [&](std::string msg) -> bool {
        if (error) {
            *error = std::move(msg);
        }
        return false;
    };

    JsonParser parser(json);
    std::string parseError;
    int64_t version = -1;
    std::vector<HostEnum> parsedEnums;
    std::vector<HostFunction> parsedFunctions;

    bool ok = parser.ParseObject(
        [&](const std::string& key, std::string& err) -> bool {
            if (key == "version") {
                return parser.ParseInt64(version, err);
            }
            if (key == "enums") {
                return parser.ParseArray(
                    [&](std::string& arrErr) -> bool {
                        HostEnum def;
                        bool hasName = false;
                        bool hasMembers = false;
                        bool entryOk = parser.ParseObject(
                            [&](const std::string& fkey, std::string& fErr) -> bool {
                                if (fkey == "name") {
                                    hasName = true;
                                    return parser.ParseString(def.name, fErr);
                                }
                                if (fkey == "members") {
                                    hasMembers = true;
                                    return parser.ParseObject(
                                        [&](const std::string& mName, std::string& mErr) -> bool {
                                            int64_t val = 0;
                                            if (!parser.ParseInt64(val, mErr)) {
                                                return false;
                                            }
                                            def.members.emplace_back(mName, val);
                                            return true;
                                        },
                                        fErr);
                                }
                                return parser.SkipValue(fErr);
                            },
                            arrErr);
                        if (!entryOk) {
                            return false;
                        }
                        if (!hasName || !hasMembers) {
                            arrErr = "enum 항목에 name 또는 members 가 없다";
                            return false;
                        }
                        parsedEnums.push_back(std::move(def));
                        return true;
                    },
                    err);
            }
            if (key == "functions") {
                return parser.ParseArray(
                    [&](std::string& arrErr) -> bool {
                        HostFunction fn;
                        bool hasName = false;
                        bool entryOk = parser.ParseObject(
                            [&](const std::string& fkey, std::string& fErr) -> bool {
                                if (fkey == "name") {
                                    hasName = true;
                                    return parser.ParseString(fn.name, fErr);
                                }
                                if (fkey == "params") {
                                    return parser.ParseArray(
                                        [&](std::string& pErr) -> bool {
                                            std::string typeStr;
                                            if (!parser.ParseString(typeStr, pErr)) {
                                                return false;
                                            }
                                            std::optional<HostType> t = ParseManifestType(typeStr);
                                            if (!t) {
                                                pErr = "알 수 없는 호스트 타입: " + typeStr;
                                                return false;
                                            }
                                            fn.params.push_back(*t);
                                            return true;
                                        },
                                        fErr);
                                }
                                if (fkey == "variadic") {
                                    return parser.ParseBool(fn.variadic, fErr);
                                }
                                if (fkey == "returns") {
                                    if (parser.TryConsumeNull()) {
                                        fn.returns = std::nullopt;
                                        return true;
                                    }
                                    std::string typeStr;
                                    if (!parser.ParseString(typeStr, fErr)) {
                                        return false;
                                    }
                                    std::optional<HostType> t = ParseManifestType(typeStr);
                                    if (!t) {
                                        fErr = "알 수 없는 반환 타입: " + typeStr;
                                        return false;
                                    }
                                    fn.returns = *t;
                                    return true;
                                }
                                if (fkey == "waits") {
                                    return parser.ParseBool(fn.waits, fErr);
                                }
                                if (fkey == "property") {
                                    return parser.ParseBool(fn.property, fErr);
                                }
                                if (fkey == "objectMember") {
                                    return parser.ParseBool(fn.objectMember, fErr);
                                }
                                if (fkey == "formatParam") {
                                    int64_t fp = -1;
                                    if (!parser.ParseInt64(fp, fErr)) {
                                        return false;
                                    }
                                    fn.formatParam = static_cast<int>(fp);
                                    return true;
                                }
                                return parser.SkipValue(fErr);
                            },
                            arrErr);
                        if (!entryOk) {
                            return false;
                        }
                        if (!hasName || fn.name.empty()) {
                            arrErr = "function 항목에 name 이 없다";
                            return false;
                        }
                        std::string fnName = fn.name;
                        fn.callback = [fnName](HostCall&) -> std::optional<std::string> {
                            return "매니페스트에서 불러온 호스트 함수는 실행할 수 없다: " + fnName;
                        };
                        parsedFunctions.push_back(std::move(fn));
                        return true;
                    },
                    err);
            }
            return parser.SkipValue(err);
        },
        parseError);

    if (!ok) {
        return fail(std::move(parseError));
    }
    if (!parser.AtEnd()) {
        return fail("JSON 뒤에 불필요한 문자가 있다");
    }
    if (version != 1) {
        return fail(std::format("지원하지 않는 매니페스트 버전이다: {}", version));
    }

    // 기존 Host 와 충돌 검사 및 유효성 검증을 임시 복사본으로 수행해 실패 시 원본을 보존한다
    Host staged = *this;
    for (HostEnum& e : parsedEnums) {
        if (const HostEnum* existing = staged.FindEnum(e.name)) {
            if (!SameEnum(*existing, e)) {
                return fail("기존 호스트 enum 과 정의가 다르다: " + e.name);
            }
            continue;
        }
        std::string addErr;
        if (!staged.AddEnum(std::move(e), &addErr)) {
            return fail(std::move(addErr));
        }
    }
    for (HostFunction& fn : parsedFunctions) {
        const HostFunction* existing = fn.objectMember ? staged.FindObjectMember(fn.name) : staged.Find(fn.name);
        if (existing) {
            if (!SameFunctionSignature(*existing, fn)) {
                return fail("기존 호스트 함수와 시그니처가 다르다: " + fn.name);
            }
            continue;
        }
        std::string addErr;
        if (staged.Add(std::move(fn), &addErr) < 0) {
            return fail(std::move(addErr));
        }
    }

    *this = std::move(staged);
    return true;
}

}  // namespace loom
