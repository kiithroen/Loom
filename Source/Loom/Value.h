#pragma once

#include <cstdint>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>

namespace loom {

enum class ValueType : uint8_t { Nil, Bool, Int, Float, String, Handle, Vec2 };

// 2차원 벡터. 32비트 float 둘이라 8바이트이며 Value 16바이트 안에 그대로 들어간다
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const Vec2&) const = default;
};
static_assert(sizeof(Vec2) == 8);

// 스크립트 인스턴스 핸들. 슬롯 번호(id) + 세대 번호(generation). generation == 0 이면 빈 핸들(nil)
struct ObjectHandle {
    uint32_t id = 0;
    uint32_t generation = 0;

    bool IsValid() const { return generation != 0; }
    static constexpr ObjectHandle Null() { return {}; }
    bool operator==(const ObjectHandle&) const = default;
};

// VM 의 값 하나. 종류 표시(tag) + 8바이트 공용체라서 16바이트다.
// 힙에 따로 사는 것은 문자열뿐이고, 그것도 StringPool 이 들고 있어 값은 포인터만 가진다.
// 문자열은 스크립트의 상수와 호스트가 준 이름표뿐이다. VM 은 새 문자열을 만들지 않는다
struct Value {
    ValueType type = ValueType::Nil;
    union {
        int64_t integer = 0;
        double number;
        bool boolean;
        const std::string* string;
        ObjectHandle handle;
        loom::Vec2 vec2;
    };

    static Value Nil() { return {}; }
    static Value Bool(bool b) { Value v; v.type = ValueType::Bool; v.boolean = b; return v; }
    static Value Int(int64_t i) { Value v; v.type = ValueType::Int; v.integer = i; return v; }
    static Value Float(double f) { Value v; v.type = ValueType::Float; v.number = f; return v; }
    static Value String(const std::string* s) { Value v; v.type = ValueType::String; v.string = s; return v; }
    static Value Handle(ObjectHandle h) { Value v; v.type = ValueType::Handle; v.handle = h; return v; }
    static Value Vec2(loom::Vec2 xy) { Value v; v.type = ValueType::Vec2; v.vec2 = xy; return v; }
    static Value Vec2(float x, float y) { return Vec2(loom::Vec2{x, y}); }

    bool IsNumber() const { return type == ValueType::Int || type == ValueType::Float; }
    double AsDouble() const { return type == ValueType::Int ? static_cast<double>(integer) : number; }
};
static_assert(sizeof(Value) == 16);

// 문자열 인터닝. 같은 내용의 문자열은 한 번만 저장하고 같은 포인터를 돌려준다.
// 그래서 문자열 비교가 포인터 비교 한 번이다. 상수는 영구(pinned)로 두고, 실행 중 생긴 동적 문자열만 표시-청소 GC 로 회수한다
class StringPool {
public:
    StringPool() = default;
    StringPool(const StringPool&) = delete;
    StringPool& operator=(const StringPool&) = delete;

    const std::string* Intern(std::string_view text);
    const std::string* InternDynamic(std::string_view text);
    void Mark(const std::string* ptr);
    void MarkValue(const Value& value);
    size_t Sweep();

    size_t DynamicCount() const { return dynamicCount_; }
    size_t TotalCount() const { return entries_.size(); }

private:
    struct Entry {
        std::string text;
        bool pinned = false;
        bool marked = false;
    };

    std::list<Entry> entries_;
    std::unordered_map<std::string_view, Entry*> index_;
    std::unordered_map<const std::string*, Entry*> byPtr_;
    size_t dynamicCount_ = 0;
};

const char* TypeName(ValueType type);

// 실수를 찍는다. 정수처럼 보이면 .0 을 붙인다(1.0 이 1 로 찍히면 정수와 구분이 안 된다)
std::string FormatFloat(double value);
std::string FormatFloat(float value);

// 문자열을 이스케이프해 따옴표로 감싼다
std::string QuoteString(std::string_view value);

// 출력에 쓰는 글자 표현. 문자열은 따옴표 없이 그대로다
std::string ToDisplayString(const Value& value);

// 디버그 표현. 문자열은 따옴표로 감싼다
std::string Repr(const Value& value);

// ==. 정수와 실수는 수로 비교하고(1 == 1.0), 종류가 다르면 거짓이다. 문자열은 인터닝 덕에 포인터 비교다
bool ValuesEqual(const Value& a, const Value& b);

}  // namespace loom
