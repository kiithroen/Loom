#include "Framework/Json.h"

#include <cmath>
#include <cstdlib>
#include <limits>

namespace framework {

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
class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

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
        if (p < text_.size() && text_[p] == '.') {
            ++p;
            if (!IsDigit(p)) {
                return FailAt(p, "소수점 뒤에 숫자가 필요하다");
            }
            while (IsDigit(p)) {
                ++p;
            }
        }
        if (p < text_.size() && (text_[p] == 'e' || text_[p] == 'E')) {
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
        // strtod 는 널 종료 문자열이 필요해 토큰을 복사한다. 문법 검사를 마친 토큰만 넘긴다
        const std::string token(text_.substr(start, p - start));
        const double value = std::strtod(token.c_str(), nullptr);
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

JsonValue JsonValue::MakeString(std::string value) {
    JsonValue v;
    v.kind_ = Kind::String;
    v.string_ = std::move(value);
    return v;
}

JsonValue JsonValue::MakeArray(std::vector<JsonValue> items) {
    JsonValue v;
    v.kind_ = Kind::Array;
    v.items_ = std::move(items);
    return v;
}

JsonValue JsonValue::MakeObject(std::vector<Member> members) {
    JsonValue v;
    v.kind_ = Kind::Object;
    v.members_ = std::move(members);
    return v;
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
    if (kind_ != Kind::Number || !std::isfinite(number_) || number_ != std::floor(number_)) {
        return false;
    }
    if (number_ < static_cast<double>(std::numeric_limits<int>::min()) || number_ > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    out = static_cast<int>(number_);
    return true;
}

bool ParseJson(std::string_view text, JsonValue& out, std::string& error) {
    Parser parser(text);
    return parser.ParseDocument(out, error);
}

}  // namespace framework
