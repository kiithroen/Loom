#include "Loom/Host.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <format>

#include "Loom/Builtins.h"
#include "Loom/Json.h"
#include "Loom/Opcode.h"

namespace loom {

// 호스트 함수·속성·object 멤버 등록. 규칙: 멈출 수 있는 함수는 이름이 Wait 로 시작해야 하고(반대도 마찬가지),
// 속성은 인자 없이 값을 돌려주며 멈추지 않아야 한다. 이름 충돌과 Any 반환은 거부한다.
// 성공하면 등록 순번을 돌려주고, 이 순번이 바이트코드의 호스트 호출 번호가 된다
int Host::Add(HostFunction function, std::string* error, std::source_location where) {
    if (function.source.empty()) {
        function.source = where.file_name();
    }
    return Register(std::move(function), error);
}

int Host::Register(HostFunction function, std::string* error) {
    auto fail = [&](std::string msg) -> int {
        if (error) {
            *error = std::move(msg);
        }
        return -1;
    };
    if (functions_.size() >= kMaxHostFunctions) {
        return fail("호스트 함수는 65536 개까지다");
    }
    // "이름(인자, …)" 꼴이면 이름과 인자 이름으로 나눈다. 인자 이름 앞과 이름 앞에는 호스트 enum 타입을 적을 수 있다
    // ("Facing Flip(Facing dir)", 속성은 "Facing Heading"). 아래 검사는 모두 나눈 이름으로 한다
    auto trimmed = [](std::string_view text) {
        size_t first = text.find_first_not_of(" \t");
        size_t last = text.find_last_not_of(" \t");
        return first == std::string_view::npos ? std::string_view() : text.substr(first, last - first + 1);
    };
    // "타입 이름" 을 {타입, 이름}으로 나눈다. 이름은 마지막 낱말이고 타입을 적지 않았으면 타입이 비었다
    auto splitTyped = [&](std::string_view text) -> std::pair<std::string_view, std::string_view> {
        text = trimmed(text);
        size_t gap = text.find_last_of(" \t");
        if (gap == std::string_view::npos) {
            return {std::string_view(), text};
        }
        return {trimmed(text.substr(0, gap)), text.substr(gap + 1)};
    };
    bool namedParams = !function.paramNames.empty();
    std::vector<std::string> notedParamEnums;  // 등록 이름에 적은 인자 enum 타입(paramNames 와 같은 자리)
    std::string notedReturnEnum;
    {
        size_t open = function.name.find('(');
        if (open != std::string::npos) {
            if (namedParams || function.name.back() != ')') {
                return fail("인자 이름은 이름(a, b) 꼴로 적는다: " + function.name);
            }
            std::string_view list = std::string_view(function.name).substr(open + 1, function.name.size() - open - 2);
            if (list.find_first_not_of(" \t") != std::string_view::npos) {
                while (true) {
                    size_t comma = list.find(',');
                    const auto [paramEnum, paramName] = splitTyped(list.substr(0, comma));
                    function.paramNames.emplace_back(paramName);
                    notedParamEnums.emplace_back(paramEnum);
                    if (comma == std::string_view::npos) {
                        break;
                    }
                    list.remove_prefix(comma + 1);
                }
            }
            namedParams = true;
        }
        const auto [returnEnum, name] = splitTyped(std::string_view(function.name).substr(0, open));
        notedReturnEnum = std::string(returnEnum);
        std::string plainName(name);
        if (plainName.empty() && (open != std::string::npos || !notedReturnEnum.empty())) {
            return fail("호스트 함수 이름이 비었다");
        }
        function.name = std::move(plainName);
    }
    if (function.objectMember && (function.params.empty() || function.params[0] != HostType::Object)) {
        return fail("object 멤버는 첫 인자가 Object 여야 한다: " + function.name);
    }
    const size_t receiver = function.objectMember ? 1 : 0;
    if (namedParams) {
        size_t visible = function.params.size() - receiver;
        if (function.paramNames.size() != visible) {
            return fail(std::format("인자 이름 수({})가 인자 수({})와 다르다: {}", function.paramNames.size(), visible,
                                    function.name));
        }
        for (size_t i = 0; i < function.paramNames.size(); i++) {
            const std::string& paramName = function.paramNames[i];
            bool valid = !paramName.empty() && !std::isdigit(static_cast<unsigned char>(paramName[0]));
            for (char c : paramName) {
                valid = valid && (std::isalnum(static_cast<unsigned char>(c)) || c == '_');
            }
            if (!valid) {
                return fail(std::format("인자 이름이 올바르지 않다('{}'): {}", paramName, function.name));
            }
            for (size_t j = 0; j < i; j++) {
                if (function.paramNames[j] == paramName) {
                    return fail(std::format("인자 이름이 겹친다('{}'): {}", paramName, function.name));
                }
            }
        }
    }
    // 등록 이름에 적은 enum 타입을 paramEnums·returnEnum 으로 옮긴다. 필드에 직접 적은 것과 다르면 거부한다
    for (size_t i = 0; i < notedParamEnums.size(); i++) {
        if (notedParamEnums[i].empty()) {
            continue;
        }
        const size_t slot = i + receiver;
        if (function.paramEnums.size() <= slot) {
            function.paramEnums.resize(slot + 1);
        }
        if (!function.paramEnums[slot].empty() && function.paramEnums[slot] != notedParamEnums[i]) {
            return fail(std::format("enum 타입을 서로 다르게 두 번 적었다('{}', '{}'): {}", function.paramEnums[slot],
                                    notedParamEnums[i], function.name));
        }
        function.paramEnums[slot] = std::move(notedParamEnums[i]);
    }
    if (!notedReturnEnum.empty()) {
        if (!function.returnEnum.empty() && function.returnEnum != notedReturnEnum) {
            return fail(std::format("enum 타입을 서로 다르게 두 번 적었다('{}', '{}'): {}", function.returnEnum,
                                    notedReturnEnum, function.name));
        }
        function.returnEnum = std::move(notedReturnEnum);
    }
    // enum 타입을 적은 자리는 이미 등록한 호스트 enum 이어야 하고 C++ 쪽 값은 정수(Int)여야 한다.
    // paramEnums 는 비었거나 params 와 같은 길이로 맞춰 둔다(매니페스트·시그니처 비교가 이 꼴에 기댄다)
    while (!function.paramEnums.empty() && function.paramEnums.back().empty()) {
        function.paramEnums.pop_back();
    }
    if (function.paramEnums.size() > function.params.size()) {
        return fail(std::format("enum 타입 수({})가 인자 수({})보다 많다: {}", function.paramEnums.size(),
                                function.params.size(), function.name));
    }
    for (size_t i = 0; i < function.paramEnums.size(); i++) {
        const std::string& enumName = function.paramEnums[i];
        if (enumName.empty()) {
            continue;
        }
        if (!FindEnum(enumName)) {
            return fail(std::format("등록된 호스트 enum 이 아니다('{}'): {}", enumName, function.name));
        }
        if (function.params[i] != HostType::Int) {
            return fail(std::format("enum 타입({})을 적은 인자는 Int 여야 한다(받은 타입: {}): {}", enumName,
                                    HostTypeName(function.params[i]), function.name));
        }
    }
    if (!function.paramEnums.empty()) {
        function.paramEnums.resize(function.params.size());
    }
    if (!function.returnEnum.empty()) {
        if (!FindEnum(function.returnEnum)) {
            return fail(std::format("등록된 호스트 enum 이 아니다('{}'): {}", function.returnEnum, function.name));
        }
        if (function.returns != HostType::Int) {
            return fail(std::format("enum 타입({})을 적은 반환은 Int 여야 한다(받은 타입: {}): {}", function.returnEnum,
                                    function.returns ? HostTypeName(*function.returns) : "없음", function.name));
        }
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
    dispatch_.reserve(dispatch_.size() + 1);
    functions_.reserve(functions_.size() + 1);
    dispatch_.push_back(
        {std::move(function.callback), static_cast<uint16_t>(function.params.size()), function.waits});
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

bool Host::AddEnum(HostEnum def, std::string* error, std::source_location where) {
    if (def.source.empty()) {
        def.source = where.file_name();
    }
    return RegisterEnum(std::move(def), error);
}

bool Host::RegisterEnum(HostEnum def, std::string* error) {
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

bool Host::Enum(std::string name, std::initializer_list<HostEnumMember> members, std::string* error,
                std::source_location where) {
    HostEnum def;
    def.name = std::move(name);
    def.source = where.file_name();
    def.members.reserve(members.size());
    for (const HostEnumMember& m : members) {
        def.members.emplace_back(std::string(m.name), m.value);
    }
    return RegisterEnum(std::move(def), error);
}

const HostEnum* Host::FindEnum(std::string_view name) const {
    int index = IndexOfEnum(name);
    return index < 0 ? nullptr : &enums_[index];
}

int Host::IndexOfEnum(std::string_view name) const {
    for (size_t i = 0; i < enums_.size(); i++) {
        if (enums_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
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

// 등록 파일 경로(UTF-8)를 base 폴더 기준 '/' 구분 상대 경로로 바꾼다. base 가 비면 그대로 둔다.
// 절대 경로가 아니거나(컴파일러가 상대 경로로 기록) 다른 드라이브라 바꿀 수 없으면 빈 문자열이다
std::string ManifestSourcePath(const std::string& source, std::string_view base) {
    namespace fs = std::filesystem;
    if (source.empty() || base.empty()) {
        return source;
    }
    auto fromUtf8 = [](std::string_view s) {
        return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
    };
    // 컴파일러가 적은 대소문자·구분자가 실제와 다를 수 있어 있는 경로는 실제 경로로 맞춘 뒤 비교한다
    auto resolve = [](const fs::path& p) {
        std::error_code ec;
        fs::path real = fs::weakly_canonical(p, ec);
        return ec ? p.lexically_normal() : real;
    };
    const fs::path file = fromUtf8(source);
    if (!file.is_absolute()) {
        return {};
    }
    std::error_code ec;
    const fs::path baseDir = fs::absolute(fromUtf8(base), ec);
    if (ec) {
        return {};
    }
    const fs::path rel = resolve(file).lexically_relative(resolve(baseDir));
    if (rel.empty()) {
        return {};
    }
    const std::u8string u8 = rel.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool SameEnum(const HostEnum& a, const HostEnum& b) {
    return a.name == b.name && a.members == b.members;
}

// 매니페스트 비교용. 호스트 함수는 콜백을 제외한 시그니처만 같으면 같은 함수로 본다. enum 타입은 컴파일 검사를 바꾸므로 함께 본다.
// 읽은 쪽(b)의 paramEnums 는 아직 Register 를 거치지 않아 뒤쪽 빈 자리가 남았을 수 있으니 길이를 맞춰 견준다
bool SameFunctionSignature(const HostFunction& a, const HostFunction& b) {
    auto enumAt = [](const HostFunction& fn, size_t i) {
        return i < fn.paramEnums.size() ? std::string_view(fn.paramEnums[i]) : std::string_view();
    };
    for (size_t i = 0; i < std::max(a.paramEnums.size(), b.paramEnums.size()); i++) {
        if (enumAt(a, i) != enumAt(b, i)) {
            return false;
        }
    }
    return a.name == b.name && a.params == b.params && a.variadic == b.variadic && a.returns == b.returns &&
           a.waits == b.waits && a.property == b.property && a.objectMember == b.objectMember &&
           a.formatParam == b.formatParam && a.returnEnum == b.returnEnum;
}

}  // namespace

// 호스트 시그니처(enum·함수)를 JSON 매니페스트로 내보낸다. 호스트 앱 없이 `loom check --host` 로 스크립트를 검증하는 용도다
std::string Host::ExportManifestJson(int tickRate, std::string_view sourceBase) const {
    std::string out;
    out.reserve(2048);
    out += "{\n";
    out += "  \"version\": 1,\n";
    out += std::format("  \"tickRate\": {},\n", tickRate);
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
            out += " }";
            if (const std::string source = ManifestSourcePath(e.source, sourceBase); !source.empty()) {
                out += ",\n      \"source\": ";
                AppendJsonString(out, source);
            }
            out += "\n";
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
            out += "      \"paramNames\": [";
            for (size_t p = 0; p < fn.paramNames.size(); p++) {
                if (p > 0) {
                    out += ", ";
                }
                AppendJsonString(out, fn.paramNames[p]);
            }
            out += "],\n";
            // enum 타입은 적은 함수에만 싣는다. params 와 같은 자리이고 적지 않은 인자는 빈 문자열이다
            if (!fn.paramEnums.empty()) {
                out += "      \"paramEnums\": [";
                for (size_t p = 0; p < fn.paramEnums.size(); p++) {
                    if (p > 0) {
                        out += ", ";
                    }
                    AppendJsonString(out, fn.paramEnums[p]);
                }
                out += "],\n";
            }
            out += std::format("      \"variadic\": {},\n", fn.variadic ? "true" : "false");
            out += "      \"returns\": ";
            if (fn.returns) {
                AppendJsonString(out, ManifestTypeName(*fn.returns));
            } else {
                out += "null";
            }
            out += ",\n";
            if (!fn.returnEnum.empty()) {
                out += "      \"returnEnum\": ";
                AppendJsonString(out, fn.returnEnum);
                out += ",\n";
            }
            out += std::format("      \"waits\": {},\n", fn.waits ? "true" : "false");
            out += std::format("      \"property\": {},\n", fn.property ? "true" : "false");
            out += std::format("      \"objectMember\": {},\n", fn.objectMember ? "true" : "false");
            out += std::format("      \"formatParam\": {}", fn.formatParam);
            if (const std::string source = ManifestSourcePath(fn.source, sourceBase); !source.empty()) {
                out += ",\n      \"source\": ";
                AppendJsonString(out, source);
            }
            out += "\n";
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
bool Host::ImportManifestJson(std::string_view json, std::string* error, int* tickRate) {
    auto fail = [&](std::string msg) -> bool {
        if (error) {
            *error = std::move(msg);
        }
        return false;
    };

    JsonValue root;
    std::string parseError;
    if (!ParseJson(json, root, parseError)) {
        return fail("JSON 오류: " + parseError);
    }
    if (!root.IsObject()) {
        return fail("최상위가 객체가 아니다");
    }
    JsonReader r;
    int64_t version = -1;
    int parsedTickRate = kDefaultTickRate;
    const JsonValue* enums = nullptr;
    const JsonValue* functions = nullptr;
    if (!r.OptionalInt64(root, "version", "", version) || !r.OptionalInt(root, "tickRate", "", parsedTickRate) ||
        !r.OptionalArray(root, "enums", "", enums) || !r.OptionalArray(root, "functions", "", functions)) {
        return fail(r.Error());
    }
    if (version != 1) {
        return fail(std::format("지원하지 않는 매니페스트 버전이다: {}", version));
    }
    if (parsedTickRate <= 0) {
        return fail(std::format("tickRate 는 1 이상이어야 한다: {}", parsedTickRate));
    }

    std::vector<HostEnum> parsedEnums;
    for (size_t i = 0; enums != nullptr && i < enums->Items().size(); i++) {
        const JsonValue& item = enums->Items()[i];
        const std::string path = JsonReader::Index("enums", i);
        HostEnum def;
        if (!r.ExpectObject(item, path) || !r.ReadString(item, "name", path, def.name) ||
            !r.OptionalString(item, "source", path, def.source)) {
            return fail(r.Error());
        }
        const JsonValue* members = r.RequireObject(item, "members", path);
        if (members == nullptr) {
            return fail(r.Error());
        }
        for (const JsonValue::Member& m : members->Members()) {
            int64_t value = 0;
            if (!r.GetInt64(m.second, JsonReader::Child(JsonReader::Child(path, "members"), m.first), value)) {
                return fail(r.Error());
            }
            def.members.emplace_back(m.first, value);
        }
        parsedEnums.push_back(std::move(def));
    }

    // 빠진 선택 필드는 HostFunction 기본값을 쓴다
    std::vector<HostFunction> parsedFunctions;
    for (size_t i = 0; functions != nullptr && i < functions->Items().size(); i++) {
        const JsonValue& item = functions->Items()[i];
        const std::string path = JsonReader::Index("functions", i);
        HostFunction fn;
        const JsonValue* params = nullptr;
        const JsonValue* paramNames = nullptr;
        const JsonValue* paramEnums = nullptr;
        if (!r.ExpectObject(item, path) || !r.ReadString(item, "name", path, fn.name) ||
            !r.OptionalArray(item, "params", path, params) || !r.OptionalArray(item, "paramNames", path, paramNames) ||
            !r.OptionalArray(item, "paramEnums", path, paramEnums) ||
            !r.OptionalString(item, "returnEnum", path, fn.returnEnum) ||
            !r.OptionalBool(item, "variadic", path, fn.variadic) ||
            !r.OptionalBool(item, "waits", path, fn.waits) || !r.OptionalBool(item, "property", path, fn.property) ||
            !r.OptionalBool(item, "objectMember", path, fn.objectMember) ||
            !r.OptionalInt(item, "formatParam", path, fn.formatParam) ||
            !r.OptionalString(item, "source", path, fn.source)) {
            return fail(r.Error());
        }
        if (fn.name.empty()) {
            return fail(path + ": name 이 비었다");
        }
        for (size_t p = 0; params != nullptr && p < params->Items().size(); p++) {
            const std::string at = JsonReader::Index(JsonReader::Child(path, "params"), p);
            std::string typeName;
            if (!r.GetString(params->Items()[p], at, typeName)) {
                return fail(r.Error());
            }
            std::optional<HostType> t = ParseManifestType(typeName);
            if (!t) {
                return fail(at + ": 알 수 없는 호스트 타입: " + typeName);
            }
            fn.params.push_back(*t);
        }
        // 인자 이름의 수는 Add 가 인자 수와 맞춰 본다
        for (size_t p = 0; paramNames != nullptr && p < paramNames->Items().size(); p++) {
            const std::string at = JsonReader::Index(JsonReader::Child(path, "paramNames"), p);
            std::string paramName;
            if (!r.GetString(paramNames->Items()[p], at, paramName)) {
                return fail(r.Error());
            }
            fn.paramNames.push_back(std::move(paramName));
        }
        // enum 타입(없으면 적지 않은 것). 등록된 enum 인지와 Int 자리인지는 아래에서 걸 때 Register 가 본다(enum 을 먼저 건다)
        for (size_t p = 0; paramEnums != nullptr && p < paramEnums->Items().size(); p++) {
            const std::string at = JsonReader::Index(JsonReader::Child(path, "paramEnums"), p);
            std::string enumName;
            if (!r.GetString(paramEnums->Items()[p], at, enumName)) {
                return fail(r.Error());
            }
            fn.paramEnums.push_back(std::move(enumName));
        }
        // returns 는 null(반환 없음)이거나 타입 이름이다
        if (const JsonValue* returns = item.Find("returns"); returns != nullptr && !returns->IsNull()) {
            const std::string at = JsonReader::Child(path, "returns");
            std::string typeName;
            if (!r.GetString(*returns, at, typeName)) {
                return fail(r.Error());
            }
            std::optional<HostType> t = ParseManifestType(typeName);
            if (!t) {
                return fail(at + ": 알 수 없는 반환 타입: " + typeName);
            }
            fn.returns = *t;
        }
        std::string fnName = fn.name;
        if (fn.waits) {
            fn.waitCallback = [fnName](HostWaitCall&) -> std::optional<std::string> {
                return "매니페스트에서 불러온 호스트 함수는 실행할 수 없다: " + fnName;
            };
        } else {
            fn.callback = [fnName](HostCall&, std::string& error) -> bool {
                error = "매니페스트에서 불러온 호스트 함수는 실행할 수 없다: " + fnName;
                return false;
            };
        }
        parsedFunctions.push_back(std::move(fn));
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
        if (!staged.RegisterEnum(std::move(e), &addErr)) {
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
        if (staged.Register(std::move(fn), &addErr) < 0) {
            return fail(std::move(addErr));
        }
    }

    *this = std::move(staged);
    if (tickRate != nullptr) {
        *tickRate = parsedTickRate;
    }
    return true;
}

}  // namespace loom
