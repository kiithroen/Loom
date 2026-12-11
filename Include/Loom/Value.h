#pragma once

#include "Loom/Api.h"

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace loom {

enum class ValueType : uint8_t { Nil, Bool, Int, Float, String, Handle, Vec2, Vec3, Vec4, Quat, Color };

// 2차원 벡터. 32비트 float 둘이라 8바이트이며 Value 24바이트 안에 그대로 들어간다
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const Vec2&) const = default;
};
static_assert(sizeof(Vec2) == 8);

// 3차원 벡터. 12바이트 POD 값 타입이다
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    bool operator==(const Vec3&) const = default;
};
static_assert(sizeof(Vec3) == 12);

// 4차원 벡터. 16바이트 POD 값 타입이다
struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    bool operator==(const Vec4&) const = default;
};
static_assert(sizeof(Vec4) == 16);

// 회전 쿼터니언. 기본값은 단위 쿼터니언 (0, 0, 0, 1) 이다
struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    bool operator==(const Quat&) const = default;
};
static_assert(sizeof(Quat) == 16);

// RGBA 색상. 기본값은 불투명 검정 (0, 0, 0, 1) 이다
struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;

    bool operator==(const Color&) const = default;
};
static_assert(sizeof(Color) == 16);

// 스크립트 인스턴스 핸들. 슬롯 번호(id) + 세대 번호(generation). generation == 0 이면 빈 핸들(nil)
struct ObjectHandle {
    uint32_t id = 0;
    uint32_t generation = 0;

    bool IsValid() const { return generation != 0; }
    static constexpr ObjectHandle Null() { return {}; }
    bool operator==(const ObjectHandle&) const = default;
};

// 인터닝된 문자열 핸들. 0 이면 빈 핸들(nil)
struct StringId {
    uint32_t index = 0;

    bool IsValid() const { return index != 0; }
    static constexpr StringId Null() { return {}; }
    bool operator==(const StringId&) const = default;
};

// VM 의 값 하나. 종류 표시(tag) + 16바이트 공용체라서 24바이트다.
// 힙에 따로 사는 것은 문자열뿐이고, 그것도 StringPool 이 들고 있어 값은 StringId(uint32_t) 만 가진다.
// 상수 문자열은 영구로 두고, 잇기(+)·호스트 함수가 실행 중 만든 문자열은 틱 끝 GC 가 회수한다(Scheduler::CollectGarbage)
struct Value {
    ValueType type = ValueType::Nil;
    union {
        int64_t integer = 0;
        double number;
        bool boolean;
        StringId stringId;
        ObjectHandle handle;
        loom::Vec2 vec2;
        loom::Vec3 vec3;
        loom::Vec4 vec4;
        loom::Quat quat;
        loom::Color color;
    };

    static Value Nil() { return {}; }
    static Value Bool(bool b) { Value v; v.type = ValueType::Bool; v.boolean = b; return v; }
    static Value Int(int64_t i) { Value v; v.type = ValueType::Int; v.integer = i; return v; }
    static Value Float(double f) { Value v; v.type = ValueType::Float; v.number = f; return v; }
    static Value String(StringId id) { Value v; v.type = ValueType::String; v.stringId = id; return v; }
    static Value Handle(ObjectHandle h) { Value v; v.type = ValueType::Handle; v.handle = h; return v; }
    static Value Vec2(loom::Vec2 xy) { Value v; v.type = ValueType::Vec2; v.vec2 = xy; return v; }
    static Value Vec2(float x, float y) { return Vec2(loom::Vec2{x, y}); }
    static Value Vec3(loom::Vec3 xyz) { Value v; v.type = ValueType::Vec3; v.vec3 = xyz; return v; }
    static Value Vec3(float x, float y, float z) { return Vec3(loom::Vec3{x, y, z}); }
    static Value Vec4(loom::Vec4 xyzw) { Value v; v.type = ValueType::Vec4; v.vec4 = xyzw; return v; }
    static Value Vec4(float x, float y, float z, float w) { return Vec4(loom::Vec4{x, y, z, w}); }
    static Value Quat(loom::Quat q) { Value v; v.type = ValueType::Quat; v.quat = q; return v; }
    static Value Quat(float x, float y, float z, float w) { return Quat(loom::Quat{x, y, z, w}); }
    static Value Color(loom::Color rgba) { Value v; v.type = ValueType::Color; v.color = rgba; return v; }
    static Value Color(float r, float g, float b, float a = 1.0f) { return Color(loom::Color{r, g, b, a}); }

    bool IsNumber() const { return type == ValueType::Int || type == ValueType::Float; }
    double AsDouble() const { return type == ValueType::Int ? static_cast<double>(integer) : number; }
};
static_assert(sizeof(Value) == 24);

// 문자열 인터닝. 같은 내용의 문자열은 한 번만 저장하고 같은 StringId 를 돌려준다.
// 그래서 문자열 비교가 정수 비교 한 번이다. 상수는 영구(pinned)로 두고, 실행 중 생긴 동적 문자열만 표시-청소 GC 로 회수한다
class LOOM_API StringPool {
public:
    StringPool() = default;
    StringPool(const StringPool&) = delete;
    StringPool& operator=(const StringPool&) = delete;

    StringId Intern(std::string_view text);
    StringId InternDynamic(std::string_view text);
    std::string_view Get(StringId id) const;
    const std::string& GetString(StringId id) const;
    bool IsValid(StringId id) const;
    void Mark(StringId id);
    void MarkValue(const Value& value);
    size_t Sweep();

    size_t DynamicCount() const { return dynamicCount_; }
    size_t TotalCount() const { return totalCount_; }

private:
    struct Slot {
        std::string text;
        bool alive = false;
        bool pinned = false;
        bool marked = false;
    };

    StringId Insert(std::string_view text, bool pinned);

    std::deque<Slot> slots_;  // 1-based StringId (slots_[id.index - 1])
    std::vector<uint32_t> freeList_;
    std::unordered_map<std::string_view, uint32_t> index_;
    size_t dynamicCount_ = 0;
    size_t totalCount_ = 0;
};

LOOM_API const char* TypeName(ValueType type);

// 실수를 찍는다. 정수처럼 보이면 .0 을 붙인다(1.0 이 1 로 찍히면 정수와 구분이 안 된다)
LOOM_API std::string FormatFloat(double value);
LOOM_API std::string FormatFloat(float value);

// 문자열을 이스케이프해 따옴표로 감싼다
LOOM_API std::string QuoteString(std::string_view value);

// 출력에 쓰는 글자 표현. 문자열은 따옴표 없이 그대로다
LOOM_API std::string ToDisplayString(const Value& value, const StringPool& strings);

// 디버그 표현. 문자열은 따옴표로 감싼다
LOOM_API std::string Repr(const Value& value, const StringPool& strings);

// ==. 정수와 실수는 수로 정확히 비교하고(1 == 1.0, 2^53 을 넘는 정수도 정확하다), 종류가 다르면 거짓이다. 문자열은 인터닝 덕에 포인터 비교다
LOOM_API bool ValuesEqualSlow(const Value& a, const Value& b);

inline bool ValuesEqual(const Value& a, const Value& b) {
    if (a.type == b.type) {
        switch (a.type) {
            case ValueType::Int: return a.integer == b.integer;
            case ValueType::Float: return a.number == b.number;
            case ValueType::Bool: return a.boolean == b.boolean;
            case ValueType::String: return a.stringId == b.stringId;
            case ValueType::Handle: return a.handle == b.handle;
            case ValueType::Nil: return true;
            default: return ValuesEqualSlow(a, b);
        }
    }
    return ValuesEqualSlow(a, b);
}

}  // namespace loom
