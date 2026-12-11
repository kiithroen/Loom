#include "Loom/Json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>

namespace loom {

namespace {

const std::string& EmptyString() {
    static const std::string empty;
    return empty;
}

const std::vector<JsonValue>& EmptyItems() {
    static const std::vector<JsonValue> empty;
    return empty;
}

const std::vector<JsonValue::Member>& EmptyMembers() {
    static const std::vector<JsonValue::Member> empty;
    return empty;
}

// 중첩 깊이 상한. 재귀 파서가 악의적인 입력으로 스택을 넘기지 않게 한다
constexpr int kMaxDepth = 256;

void AppendUtf8(std::string& out, unsigned codePoint) {
    if (codePoint < 0x80) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

// 재귀 하강 파서. 실패하면 error_ 에 위치와 까닭을 넣고 false 를 돌려주며, 호출한 쪽은 그대로 위로 전달한다
class JsonParser {
public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    bool ParseDocument(JsonValue& out, std::string& error) {
        if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF && static_cast<unsigned char>(text_[1]) == 0xBB &&
            static_cast<unsigned char>(text_[2]) == 0xBF) {
            pos_ = 3;
        }
        SkipWhitespace();
        JsonValue value;
        if (!ParseValue(value, 0)) {
            error = error_;
            return false;
        }
        SkipWhitespace();
        if (pos_ < text_.size()) {
            Fail("값 뒤에 다른 글자가 있다");
            error = error_;
            return false;
        }
        out = std::move(value);
        return true;
    }

private:
    bool Fail(const char* reason) { return FailAt(pos_, reason); }

    bool FailAt(size_t position, const char* reason) {
        int line = 1;
        size_t lineStart = 0;
        for (size_t i = 0; i < position && i < text_.size(); ++i) {
            if (text_[i] == '\n') {
                ++line;
                lineStart = i + 1;
            }
        }
        error_ = std::to_string(line) + ":" + std::to_string(position - lineStart + 1) + ": " + reason;
        return false;
    }

    void SkipWhitespace() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                break;
            }
            ++pos_;
        }
    }

    bool ConsumeLiteral(std::string_view word) {
        if (text_.substr(pos_, word.size()) != word) {
            return false;
        }
        pos_ += word.size();
        return true;
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (pos_ >= text_.size()) {
            return Fail("값이 필요하지만 입력이 끝났다");
        }
        const char c = text_[pos_];
        switch (c) {
        case '{':
            return ParseObject(out, depth);
        case '[':
            return ParseArray(out, depth);
        case '"': {
            std::string s;
            if (!ParseString(s)) {
                return false;
            }
            out = JsonValue::MakeString(std::move(s));
            return true;
        }
        case 't':
            if (ConsumeLiteral("true")) {
                out = JsonValue::MakeBool(true);
                return true;
            }
            return Fail("알 수 없는 값이다");
        case 'f':
            if (ConsumeLiteral("false")) {
                out = JsonValue::MakeBool(false);
                return true;
            }
            return Fail("알 수 없는 값이다");
        case 'n':
            if (ConsumeLiteral("null")) {
                out = JsonValue();
                return true;
            }
            return Fail("알 수 없는 값이다");
        default:
            if (c == '-' || (c >= '0' && c <= '9')) {
                return ParseNumber(out);
            }
            return Fail("알 수 없는 값이다");
        }
    }

    bool ParseArray(JsonValue& out, int depth) {
        if (depth + 1 > kMaxDepth) {
            return Fail("중첩이 너무 깊다");
        }
        ++pos_;  // '['
        std::vector<JsonValue> items;
        SkipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            out = JsonValue::MakeArray(std::move(items));
            return true;
        }
        while (true) {
            SkipWhitespace();
            JsonValue item;
            if (!ParseValue(item, depth + 1)) {
                return false;
            }
            items.push_back(std::move(item));
            SkipWhitespace();
            if (pos_ >= text_.size()) {
                return Fail("배열이 닫히지 않았다");
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                break;
            }
            return Fail("',' 또는 ']' 가 필요하다");
        }
        out = JsonValue::MakeArray(std::move(items));
        return true;
    }

    bool ParseObject(JsonValue& out, int depth) {
        if (depth + 1 > kMaxDepth) {
            return Fail("중첩이 너무 깊다");
        }
        ++pos_;  // '{'
        std::vector<JsonValue::Member> members;
        SkipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            out = JsonValue::MakeObject(std::move(members));
            return true;
        }
        while (true) {
            SkipWhitespace();
            if (pos_ >= text_.size()) {
                return Fail("객체가 닫히지 않았다");
            }
            if (text_[pos_] != '"') {
                return Fail("멤버 이름 문자열이 필요하다");
            }
            std::string key;
            if (!ParseString(key)) {
                return false;
            }
            SkipWhitespace();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return Fail("':' 가 필요하다");
            }
            ++pos_;
            SkipWhitespace();
            JsonValue value;
            if (!ParseValue(value, depth + 1)) {
                return false;
            }
            members.emplace_back(std::move(key), std::move(value));
            SkipWhitespace();
            if (pos_ >= text_.size()) {
                return Fail("객체가 닫히지 않았다");
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                break;
            }
            return Fail("',' 또는 '}' 가 필요하다");
        }
        out = JsonValue::MakeObject(std::move(members));
        return true;
    }

    // 4자리 16진수를 읽는다. pos_ 는 첫 자리를 가리키고, 성공하면 4칸 넘어간다
    bool ParseHex4(unsigned& value) {
        if (pos_ + 4 > text_.size()) {
            return Fail("\\u 뒤에 16진수 4자리가 필요하다");
        }
        unsigned v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[pos_ + i];
            unsigned digit;
            if (c >= '0' && c <= '9') {
                digit = static_cast<unsigned>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                digit = static_cast<unsigned>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                digit = static_cast<unsigned>(c - 'A' + 10);
            } else {
                return FailAt(pos_ + i, "\\u 뒤에 16진수 4자리가 필요하다");
            }
            v = v * 16 + digit;
        }
        pos_ += 4;
        value = v;
        return true;
    }

    bool ParseString(std::string& out) {
        const size_t start = pos_;
        ++pos_;  // 여는 따옴표
        std::string result;
        while (true) {
            if (pos_ >= text_.size()) {
                return FailAt(start, "문자열이 닫히지 않았다");
            }
            const unsigned char c = static_cast<unsigned char>(text_[pos_]);
            if (c == '"') {
                ++pos_;
                break;
            }
            if (c < 0x20) {
                return Fail("문자열 안에 제어 문자가 있다");
            }
            if (c != '\\') {
                result.push_back(static_cast<char>(c));
                ++pos_;
                continue;
            }
            const size_t escapePos = pos_;
            ++pos_;
            if (pos_ >= text_.size()) {
                return FailAt(start, "문자열이 닫히지 않았다");
            }
            const char e = text_[pos_++];
            switch (e) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': {
                unsigned unit = 0;
                if (!ParseHex4(unit)) {
                    return false;
                }
                if (unit >= 0xDC00 && unit <= 0xDFFF) {
                    return FailAt(escapePos, "짝이 없는 하위 대리 문자다");
                }
                if (unit >= 0xD800 && unit <= 0xDBFF) {
                    if (pos_ + 1 >= text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
                        return FailAt(escapePos, "짝이 없는 상위 대리 문자다");
                    }
                    pos_ += 2;
                    unsigned low = 0;
                    if (!ParseHex4(low)) {
                        return false;
                    }
                    if (low < 0xDC00 || low > 0xDFFF) {
                        return FailAt(escapePos, "상위 대리 문자 뒤에 하위 대리 문자가 와야 한다");
                    }
                    unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                }
                AppendUtf8(result, unit);
                break;
            }
            default:
                return FailAt(escapePos, "알 수 없는 이스케이프다");
            }
        }
        out = std::move(result);
        return true;
    }

    bool IsDigit(size_t at) const { return at < text_.size() && text_[at] >= '0' && text_[at] <= '9'; }

    bool ParseNumber(JsonValue& out) {
        const size_t start = pos_;
        size_t p = pos_;
        if (text_[p] == '-') {
            ++p;
        }
        if (!IsDigit(p)) {
            return FailAt(p, "숫자에 정수부가 필요하다");
        }
        if (text_[p] == '0') {
            ++p;
            if (IsDigit(p)) {
                return FailAt(p, "숫자는 0 으로 시작하는 정수부를 가질 수 없다");
            }
        } else {
            while (IsDigit(p)) {
                ++p;
            }
        }
        const bool fraction = p < text_.size() && text_[p] == '.';
        if (fraction) {
            ++p;
            if (!IsDigit(p)) {
                return FailAt(p, "소수점 뒤에 숫자가 필요하다");
            }
            while (IsDigit(p)) {
                ++p;
            }
        }
        const bool exponent = p < text_.size() && (text_[p] == 'e' || text_[p] == 'E');
        if (exponent) {
            ++p;
            if (p < text_.size() && (text_[p] == '+' || text_[p] == '-')) {
                ++p;
            }
            if (!IsDigit(p)) {
                return FailAt(p, "지수 뒤에 숫자가 필요하다");
            }
            while (IsDigit(p)) {
                ++p;
            }
        }
        const std::string_view token = text_.substr(start, p - start);
        // 정수 리터럴은 int64 로 바로 읽는다. 범위를 넘으면 아래 strtod 로 double 만 든다
        if (!fraction && !exponent) {
            int64_t integer = 0;
            const std::from_chars_result r = std::from_chars(token.data(), token.data() + token.size(), integer);
            if (r.ec == std::errc() && r.ptr == token.data() + token.size()) {
                pos_ = p;
                out = JsonValue::MakeInteger(integer);
                return true;
            }
        }
        // strtod 는 널 종료 문자열이 필요해 토큰을 복사한다. 문법 검사를 마친 토큰만 넘긴다
        double value = 0.0;
#if defined(__ANDROID__)
        char small[64];
        std::string large;
        const char* cstr = small;
        if (token.size() < sizeof(small)) {
            std::memcpy(small, token.data(), token.size());
            small[token.size()] = '\0';
        } else {
            large.assign(token);
            cstr = large.c_str();
        }
        char* end = nullptr;
        value = std::strtod(cstr, &end);
        if (end != cstr + token.size()) {
            return FailAt(start, "숫자 형식이 잘못되었다");
        }
#else
        const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (ec == std::errc::result_out_of_range) {
            return FailAt(start, "숫자가 표현 범위를 넘는다");
        }
        if (ec != std::errc{} || ptr != token.data() + token.size()) {
            return FailAt(start, "숫자 형식이 잘못되었다");
        }
#endif
        if (!std::isfinite(value)) {
            return FailAt(start, "숫자가 표현 범위를 넘는다");
        }
        pos_ = p;
        out = JsonValue::MakeNumber(value);
        return true;
    }

    std::string_view text_;
    size_t pos_ = 0;
    std::string error_;
};

}  // namespace

// 값 하나는 가장 큰 종류(문자열·목록) 하나를 정렬 단위로 올린 크기에 종류 표시 한 칸을 더한 만큼이다.
// 종류마다 칸을 따로 두면 숫자 하나도 모든 칸을 짊어진다
constexpr size_t kJsonLargestKind =
    std::max({sizeof(std::string), sizeof(std::vector<JsonValue>), sizeof(std::vector<JsonValue::Member>), sizeof(int64_t)});
constexpr size_t kJsonAlign = alignof(JsonValue);
static_assert(sizeof(JsonValue) <= (kJsonLargestKind + kJsonAlign - 1) / kJsonAlign * kJsonAlign + kJsonAlign,
              "JsonValue 는 종류 하나만 담아야 한다");

JsonValue::JsonValue(const JsonValue& other) : int_(0) {
    CopyFrom(other);
}

JsonValue::JsonValue(JsonValue&& other) noexcept : int_(0) {
    MoveFrom(other);
}

// other 가 이 값 안의 원소일 수도 있으므로 먼저 따로 떠 둔 뒤 지금 값을 없앤다
JsonValue& JsonValue::operator=(const JsonValue& other) {
    if (this != &other) {
        JsonValue copy(other);
        Destroy();
        MoveFrom(copy);
    }
    return *this;
}

JsonValue& JsonValue::operator=(JsonValue&& other) noexcept {
    if (this != &other) {
        JsonValue taken(std::move(other));
        Destroy();
        MoveFrom(taken);
    }
    return *this;
}

JsonValue::~JsonValue() {
    Destroy();
}

void JsonValue::Destroy() noexcept {
    switch (kind_) {
    case Kind::String: std::destroy_at(&string_); break;
    case Kind::Array: std::destroy_at(&items_); break;
    case Kind::Object: std::destroy_at(&members_); break;
    default: break;
    }
    kind_ = Kind::Null;
    integer_ = false;
    int_ = 0;
}

void JsonValue::CopyFrom(const JsonValue& other) {
    switch (other.kind_) {
    case Kind::Null: break;
    case Kind::Bool: bool_ = other.bool_; break;
    case Kind::Number:
        if (other.integer_) {
            int_ = other.int_;
        } else {
            number_ = other.number_;
        }
        break;
    case Kind::String: std::construct_at(&string_, other.string_); break;
    case Kind::Array: std::construct_at(&items_, other.items_); break;
    case Kind::Object: std::construct_at(&members_, other.members_); break;
    }
    // 복사가 던지면 여기 오지 않으므로 이 값은 null 로 남는다
    kind_ = other.kind_;
    integer_ = other.integer_;
}

void JsonValue::MoveFrom(JsonValue& other) noexcept {
    switch (other.kind_) {
    case Kind::Null: break;
    case Kind::Bool: bool_ = other.bool_; break;
    case Kind::Number:
        if (other.integer_) {
            int_ = other.int_;
        } else {
            number_ = other.number_;
        }
        break;
    case Kind::String: std::construct_at(&string_, std::move(other.string_)); break;
    case Kind::Array: std::construct_at(&items_, std::move(other.items_)); break;
    case Kind::Object: std::construct_at(&members_, std::move(other.members_)); break;
    }
    kind_ = other.kind_;
    integer_ = other.integer_;
    other.Destroy();
}

JsonValue JsonValue::MakeBool(bool value) {
    JsonValue v;
    v.kind_ = Kind::Bool;
    v.bool_ = value;
    return v;
}

JsonValue JsonValue::MakeNumber(double value) {
    JsonValue v;
    v.kind_ = Kind::Number;
    v.number_ = value;
    return v;
}

JsonValue JsonValue::MakeInteger(int64_t value) {
    JsonValue v;
    v.kind_ = Kind::Number;
    v.integer_ = true;
    v.int_ = value;
    return v;
}

JsonValue JsonValue::MakeString(std::string value) {
    JsonValue v;
    std::construct_at(&v.string_, std::move(value));
    v.kind_ = Kind::String;
    return v;
}

JsonValue JsonValue::MakeArray(std::vector<JsonValue> items) {
    JsonValue v;
    std::construct_at(&v.items_, std::move(items));
    v.kind_ = Kind::Array;
    return v;
}

JsonValue JsonValue::MakeObject(std::vector<Member> members) {
    JsonValue v;
    std::construct_at(&v.members_, std::move(members));
    v.kind_ = Kind::Object;
    return v;
}

double JsonValue::AsNumber() const {
    if (kind_ != Kind::Number) {
        return 0.0;
    }
    return integer_ ? static_cast<double>(int_) : number_;
}

const std::string& JsonValue::AsString() const {
    return kind_ == Kind::String ? string_ : EmptyString();
}

const std::vector<JsonValue>& JsonValue::Items() const {
    return kind_ == Kind::Array ? items_ : EmptyItems();
}

const std::vector<JsonValue::Member>& JsonValue::Members() const {
    return kind_ == Kind::Object ? members_ : EmptyMembers();
}

const JsonValue* JsonValue::Find(std::string_view key) const {
    if (kind_ != Kind::Object) {
        return nullptr;
    }
    for (const Member& member : members_) {
        if (member.first == key) {
            return &member.second;
        }
    }
    return nullptr;
}

bool JsonValue::GetInt(int& out) const {
    if (!IsInteger() || int_ < std::numeric_limits<int>::min() || int_ > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(int_);
    return true;
}

bool JsonValue::GetInt64(int64_t& out) const {
    if (!IsInteger()) {
        return false;
    }
    out = int_;
    return true;
}

bool ParseJson(std::string_view text, JsonValue& out, std::string& error) {
    JsonParser parser(text);
    return parser.ParseDocument(out, error);
}

namespace {

// what 은 조사까지 붙인 종류 이름("정수가", "문자열이"). 키 멤버면 "key 가 정수가 아니다", 값 자체면 "정수가 아니다"
std::string NotA(std::string_view key, const char* what) {
    std::string reason;
    if (!key.empty()) {
        reason.append(key).append(" 가 ");
    }
    return reason.append(what).append(" 아니다");
}

}  // namespace

bool JsonReader::Fail(std::string_view path, std::string_view reason) {
    error_.clear();
    if (!path.empty()) {
        error_.append(path).append(": ");
    }
    error_.append(reason);
    return false;
}

std::string JsonReader::Child(std::string_view path, std::string_view key) {
    std::string out(path);
    if (!out.empty()) {
        out.push_back('.');
    }
    return out.append(key);
}

std::string JsonReader::Index(std::string_view path, size_t index) {
    return std::string(path).append("[").append(std::to_string(index)).append("]");
}

bool JsonReader::ExpectObject(const JsonValue& value, std::string_view path) {
    return value.IsObject() || Fail(path, NotA({}, "객체가"));
}

bool JsonReader::ExpectArray(const JsonValue& value, std::string_view path) {
    return value.IsArray() || Fail(path, NotA({}, "배열이"));
}

const JsonValue* JsonReader::Require(const JsonValue& obj, std::string_view key, std::string_view path) {
    const JsonValue* v = obj.Find(key);
    if (v == nullptr) {
        Fail(path, std::string(key) + " 가 없다");
    }
    return v;
}

const JsonValue* JsonReader::RequireObject(const JsonValue& obj, std::string_view key, std::string_view path) {
    const JsonValue* v = Require(obj, key, path);
    if (v != nullptr && !v->IsObject()) {
        Fail(path, NotA(key, "객체가"));
        return nullptr;
    }
    return v;
}

const JsonValue* JsonReader::RequireArray(const JsonValue& obj, std::string_view key, std::string_view path) {
    const JsonValue* v = Require(obj, key, path);
    if (v != nullptr && !v->IsArray()) {
        Fail(path, NotA(key, "배열이"));
        return nullptr;
    }
    return v;
}

bool JsonReader::OptionalObject(const JsonValue& obj, std::string_view key, std::string_view path, const JsonValue*& out) {
    out = obj.Find(key);
    if (out != nullptr && !out->IsObject()) {
        out = nullptr;
        return Fail(path, NotA(key, "객체가"));
    }
    return true;
}

bool JsonReader::OptionalArray(const JsonValue& obj, std::string_view key, std::string_view path, const JsonValue*& out) {
    out = obj.Find(key);
    if (out != nullptr && !out->IsArray()) {
        out = nullptr;
        return Fail(path, NotA(key, "배열이"));
    }
    return true;
}

namespace {

// 값 하나를 T 로 바꾼다. 종류가 맞지 않으면 false
bool Convert(const JsonValue& v, std::string& out) {
    if (!v.IsString()) {
        return false;
    }
    out = v.AsString();
    return true;
}
bool Convert(const JsonValue& v, bool& out) {
    if (!v.IsBool()) {
        return false;
    }
    out = v.AsBool();
    return true;
}
bool Convert(const JsonValue& v, int& out) { return v.GetInt(out); }
bool Convert(const JsonValue& v, int64_t& out) { return v.GetInt64(out); }
bool Convert(const JsonValue& v, double& out) {
    if (!v.IsNumber()) {
        return false;
    }
    out = v.AsNumber();
    return true;
}
bool Convert(const JsonValue& v, float& out) {
    if (!v.IsNumber()) {
        return false;
    }
    const double d = v.AsNumber();
    if (d < -static_cast<double>(std::numeric_limits<float>::max()) ||
        d > static_cast<double>(std::numeric_limits<float>::max())) {
        return false;
    }
    out = static_cast<float>(d);
    return true;
}

const char* TypeName(const std::string*) { return "문자열이"; }
const char* TypeName(const bool*) { return "불리언이"; }
const char* TypeName(const int*) { return "정수가"; }
const char* TypeName(const int64_t*) { return "정수가"; }
const char* TypeName(const double*) { return "숫자가"; }
const char* TypeName(const float*) { return "숫자가"; }

// 값을 T 로 바꾸지 못한 까닭. int 는 정수 리터럴인데 범위를 넘는 경우를 따로 알린다
template <typename T>
std::string Mismatch(std::string_view key, const JsonValue&, const T* tag) {
    return NotA(key, TypeName(tag));
}
std::string Mismatch(std::string_view key, const JsonValue& v, const int* tag) {
    if (!v.IsInteger()) {
        return NotA(key, TypeName(tag));
    }
    std::string reason;
    if (!key.empty()) {
        reason.append(key).append(" 가 ");
    }
    return reason.append("int 범위를 넘는다");
}

}  // namespace

// Read*·Optional*·Get* 의 공통 본체. 실패해도 out 은 그대로다
template <typename T>
static bool ReadMember(JsonReader& r, const JsonValue& obj, std::string_view key, std::string_view path, bool required, T& out) {
    const JsonValue* v = obj.Find(key);
    if (v == nullptr) {
        return required ? r.Fail(path, std::string(key) + " 가 없다") : true;
    }
    T value{};
    if (!Convert(*v, value)) {
        return r.Fail(path, Mismatch(key, *v, &value));
    }
    out = std::move(value);
    return true;
}

template <typename T>
static bool ReadValue(JsonReader& r, const JsonValue& v, std::string_view path, T& out) {
    T value{};
    if (!Convert(v, value)) {
        return r.Fail(path, Mismatch({}, v, &value));
    }
    out = std::move(value);
    return true;
}

bool JsonReader::ReadString(const JsonValue& obj, std::string_view key, std::string_view path, std::string& out) { return ReadMember(*this, obj, key, path, true, out); }
bool JsonReader::ReadBool(const JsonValue& obj, std::string_view key, std::string_view path, bool& out) { return ReadMember(*this, obj, key, path, true, out); }
bool JsonReader::ReadInt(const JsonValue& obj, std::string_view key, std::string_view path, int& out) { return ReadMember(*this, obj, key, path, true, out); }
bool JsonReader::ReadInt64(const JsonValue& obj, std::string_view key, std::string_view path, int64_t& out) { return ReadMember(*this, obj, key, path, true, out); }
bool JsonReader::ReadNumber(const JsonValue& obj, std::string_view key, std::string_view path, double& out) { return ReadMember(*this, obj, key, path, true, out); }
bool JsonReader::ReadFloat(const JsonValue& obj, std::string_view key, std::string_view path, float& out) { return ReadMember(*this, obj, key, path, true, out); }

bool JsonReader::OptionalString(const JsonValue& obj, std::string_view key, std::string_view path, std::string& out) { return ReadMember(*this, obj, key, path, false, out); }
bool JsonReader::OptionalBool(const JsonValue& obj, std::string_view key, std::string_view path, bool& out) { return ReadMember(*this, obj, key, path, false, out); }
bool JsonReader::OptionalInt(const JsonValue& obj, std::string_view key, std::string_view path, int& out) { return ReadMember(*this, obj, key, path, false, out); }
bool JsonReader::OptionalInt64(const JsonValue& obj, std::string_view key, std::string_view path, int64_t& out) { return ReadMember(*this, obj, key, path, false, out); }
bool JsonReader::OptionalNumber(const JsonValue& obj, std::string_view key, std::string_view path, double& out) { return ReadMember(*this, obj, key, path, false, out); }
bool JsonReader::OptionalFloat(const JsonValue& obj, std::string_view key, std::string_view path, float& out) { return ReadMember(*this, obj, key, path, false, out); }

bool JsonReader::GetString(const JsonValue& value, std::string_view path, std::string& out) { return ReadValue(*this, value, path, out); }
bool JsonReader::GetBool(const JsonValue& value, std::string_view path, bool& out) { return ReadValue(*this, value, path, out); }
bool JsonReader::GetInt(const JsonValue& value, std::string_view path, int& out) { return ReadValue(*this, value, path, out); }
bool JsonReader::GetInt64(const JsonValue& value, std::string_view path, int64_t& out) { return ReadValue(*this, value, path, out); }
bool JsonReader::GetNumber(const JsonValue& value, std::string_view path, double& out) { return ReadValue(*this, value, path, out); }
bool JsonReader::GetFloat(const JsonValue& value, std::string_view path, float& out) { return ReadValue(*this, value, path, out); }

}  // namespace loom
