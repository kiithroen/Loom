#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace framework {

// JSON 값 하나(DOM). 객체 멤버는 읽은 순서를 지키고 같은 키가 여러 번 나오면 모두 남긴다(Find 는 처음 것을 준다).
// 숫자는 double 하나로 든다. 에디터·데이터 파일을 읽는 데만 쓰고 쓰기(직렬화)는 하지 않는다
class JsonValue {
public:
    enum class Kind : unsigned char { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::string, JsonValue>;

    JsonValue() = default;
    static JsonValue MakeBool(bool value);
    static JsonValue MakeNumber(double value);
    static JsonValue MakeString(std::string value);
    static JsonValue MakeArray(std::vector<JsonValue> items);
    static JsonValue MakeObject(std::vector<Member> members);

    Kind GetKind() const { return kind_; }
    bool IsNull() const { return kind_ == Kind::Null; }
    bool IsBool() const { return kind_ == Kind::Bool; }
    bool IsNumber() const { return kind_ == Kind::Number; }
    bool IsString() const { return kind_ == Kind::String; }
    bool IsArray() const { return kind_ == Kind::Array; }
    bool IsObject() const { return kind_ == Kind::Object; }

    // 종류가 다르면 기본값(false, 0, 빈 문자열·목록)을 준다
    bool AsBool() const { return kind_ == Kind::Bool && bool_; }
    double AsNumber() const { return kind_ == Kind::Number ? number_ : 0.0; }
    const std::string& AsString() const;
    const std::vector<JsonValue>& Items() const;
    const std::vector<Member>& Members() const;

    // 객체의 key 멤버. 객체가 아니거나 없으면 nullptr
    const JsonValue* Find(std::string_view key) const;
    // 소수부가 없고 int 범위에 드는 숫자면 out 에 넣고 true
    bool GetInt(int& out) const;

private:
    Kind kind_ = Kind::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<JsonValue> items_;
    std::vector<Member> members_;
};

// RFC 8259 JSON 문서 하나를 읽는다. 앞뒤 공백과 UTF-8 BOM 은 건너뛰고, 값 뒤에 다른 글자가 있으면 실패한다.
// 문자열의 \u 이스케이프(대리 쌍 포함)는 UTF-8 로 푼다. 실패하면 error 에 "줄:칸: 까닭"(1부터, 칸은 바이트)을 넣고 out 은 그대로 둔다
bool ParseJson(std::string_view text, JsonValue& out, std::string& error);

}  // namespace framework
