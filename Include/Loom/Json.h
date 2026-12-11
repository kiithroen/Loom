#pragma once

#include "Loom/Api.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loom {

// JSON 값 하나(DOM). 객체 멤버는 읽은 순서를 지키고 같은 키가 여러 번 나오면 모두 남긴다(Find 는 처음 것을 준다).
// 숫자는 double 이고, 소수점·지수 없이 쓴 정수 리터럴이 int64 범위면 double 대신 정확한 int64 로 든다.
// 종류마다 하나만 담는 공용체라 크기는 가장 큰 종류(문자열) 하나에 종류 표시를 더한 만큼이다.
// 옮기면(move) 원본은 null 이 된다. 매니페스트·에디터·데이터 파일을 읽는 데만 쓰고 쓰기(직렬화)는 하지 않는다
class LOOM_API JsonValue {
public:
    enum class Kind : unsigned char { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::string, JsonValue>;

    JsonValue() noexcept : int_(0) {}
    JsonValue(const JsonValue& other);
    JsonValue(JsonValue&& other) noexcept;
    JsonValue& operator=(const JsonValue& other);
    JsonValue& operator=(JsonValue&& other) noexcept;
    ~JsonValue();

    static JsonValue MakeBool(bool value);
    static JsonValue MakeNumber(double value);
    // 정수 리터럴로 읽은 숫자. IsInteger 가 참이다
    static JsonValue MakeInteger(int64_t value);
    static JsonValue MakeString(std::string value);
    static JsonValue MakeArray(std::vector<JsonValue> items);
    static JsonValue MakeObject(std::vector<Member> members);

    Kind GetKind() const { return kind_; }
    bool IsNull() const { return kind_ == Kind::Null; }
    bool IsBool() const { return kind_ == Kind::Bool; }
    bool IsNumber() const { return kind_ == Kind::Number; }
    // 소수점·지수 없는 정수 리터럴이고 int64 범위인 숫자
    bool IsInteger() const { return kind_ == Kind::Number && integer_; }
    bool IsString() const { return kind_ == Kind::String; }
    bool IsArray() const { return kind_ == Kind::Array; }
    bool IsObject() const { return kind_ == Kind::Object; }

    // 종류가 다르면 기본값(false, 0, 빈 문자열·목록)을 준다
    bool AsBool() const { return kind_ == Kind::Bool && bool_; }
    double AsNumber() const;
    const std::string& AsString() const;
    const std::vector<JsonValue>& Items() const;
    const std::vector<Member>& Members() const;

    // 객체의 key 멤버. 객체가 아니거나 없으면 nullptr
    const JsonValue* Find(std::string_view key) const;
    // 정수 리터럴(IsInteger)이고 범위에 들면 out 에 넣고 true. 1.0·1e3 처럼 쓴 숫자는 정수로 보지 않는다
    bool GetInt(int& out) const;
    bool GetInt64(int64_t& out) const;

private:
    // 지금 종류의 값을 없애고 null 이 된다
    void Destroy() noexcept;
    // 이 값이 null(담긴 것 없음)일 때만 부른다. other 의 종류와 값을 그대로 가져온다
    void CopyFrom(const JsonValue& other);
    void MoveFrom(JsonValue& other) noexcept;

    Kind kind_ = Kind::Null;
    bool integer_ = false;  // Number 일 때 int_ 를 쓰는지(정수 리터럴), number_ 를 쓰는지
    // kind_ 가 고르는 한 가지만 살아 있다. Null 은 int_ 를 0 으로 둔다
    union {
        bool bool_;
        int64_t int_;
        double number_;
        std::string string_;
        std::vector<JsonValue> items_;
        std::vector<Member> members_;
    };
};

// RFC 8259 JSON 문서 하나를 읽는다. 앞뒤 공백과 UTF-8 BOM 은 건너뛰고, 값 뒤에 다른 글자가 있으면 실패한다.
// 문자열의 \u 이스케이프(대리 쌍 포함)는 UTF-8 로 푼다. 실패하면 error 에 "줄:칸: 까닭"(1부터, 칸은 바이트)을 넣고 out 은 그대로 둔다
LOOM_API bool ParseJson(std::string_view text, JsonValue& out, std::string& error);

// DOM 을 스키마에 맞춰 읽는 도우미. 실패하면 Error() 에 "경로: 까닭"(경로가 비면 까닭만)을 남기고 false·nullptr 를 준다.
// 경로는 "levels[0].layerInstances[1]" 처럼 읽는 자리를 가리키며 Child·Index 로 만든다.
// Read*·Require* 는 키가 없으면 실패하고, Optional* 은 키가 없으면 out 을 그대로 두고 성공한다. 종류가 다르면(null 포함) 실패한다.
// 키 멤버의 오류는 "경로: key 가 정수가 아니다", 값 자체(Get*·Expect*)의 오류는 "경로: 정수가 아니다" 꼴이다
class LOOM_API JsonReader {
public:
    // "경로: 까닭"을 남기고 false
    bool Fail(std::string_view path, std::string_view reason);
    const std::string& Error() const { return error_; }

    // 경로 잇기: Child("a", "b") 는 "a.b"(path 가 비면 "b"), Index("a", 2) 는 "a[2]"
    static std::string Child(std::string_view path, std::string_view key);
    static std::string Index(std::string_view path, size_t index);

    bool ExpectObject(const JsonValue& value, std::string_view path);
    bool ExpectArray(const JsonValue& value, std::string_view path);

    // obj 의 key 멤버. 없으면 "key 가 없다", 종류가 다르면 "key 가 객체가 아니다"로 실패한다
    const JsonValue* Require(const JsonValue& obj, std::string_view key, std::string_view path);
    const JsonValue* RequireObject(const JsonValue& obj, std::string_view key, std::string_view path);
    const JsonValue* RequireArray(const JsonValue& obj, std::string_view key, std::string_view path);
    // 키가 없으면 out 을 nullptr 로 두고 성공한다
    bool OptionalObject(const JsonValue& obj, std::string_view key, std::string_view path, const JsonValue*& out);
    bool OptionalArray(const JsonValue& obj, std::string_view key, std::string_view path, const JsonValue*& out);

    bool ReadString(const JsonValue& obj, std::string_view key, std::string_view path, std::string& out);
    bool ReadBool(const JsonValue& obj, std::string_view key, std::string_view path, bool& out);
    // 정수 리터럴만 받는다(JsonValue::GetInt)
    bool ReadInt(const JsonValue& obj, std::string_view key, std::string_view path, int& out);
    bool ReadInt64(const JsonValue& obj, std::string_view key, std::string_view path, int64_t& out);
    // 정수 리터럴도 받는다
    bool ReadNumber(const JsonValue& obj, std::string_view key, std::string_view path, double& out);
    bool ReadFloat(const JsonValue& obj, std::string_view key, std::string_view path, float& out);

    bool OptionalString(const JsonValue& obj, std::string_view key, std::string_view path, std::string& out);
    bool OptionalBool(const JsonValue& obj, std::string_view key, std::string_view path, bool& out);
    bool OptionalInt(const JsonValue& obj, std::string_view key, std::string_view path, int& out);
    bool OptionalInt64(const JsonValue& obj, std::string_view key, std::string_view path, int64_t& out);
    bool OptionalNumber(const JsonValue& obj, std::string_view key, std::string_view path, double& out);
    bool OptionalFloat(const JsonValue& obj, std::string_view key, std::string_view path, float& out);

    // 값 하나(배열 원소 등)를 읽는다. path 는 그 값의 자리다
    bool GetString(const JsonValue& value, std::string_view path, std::string& out);
    bool GetBool(const JsonValue& value, std::string_view path, bool& out);
    bool GetInt(const JsonValue& value, std::string_view path, int& out);
    bool GetInt64(const JsonValue& value, std::string_view path, int64_t& out);
    bool GetNumber(const JsonValue& value, std::string_view path, double& out);
    bool GetFloat(const JsonValue& value, std::string_view path, float& out);

private:
    std::string error_;
};

}  // namespace loom
