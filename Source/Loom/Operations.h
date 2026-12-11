#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "Loom/Assert.h"
#include "Loom/Opcode.h"
#include "Loom/Value.h"

namespace loom {

// 연산 규칙(Docs/vm.md "값과 명령")은 여기 한 곳에만 있다. VM 의 타입별 명령과 컴파일러의 상수 접기가 같이 쓴다.
// 두 곳에 따로 적으면 언젠가 어긋나고, 그러면 접은 결과와 실행한 결과가 달라진다.
// 피연산자 타입이 명령에 맞는지는 컴파일러가 보장한다(정적 타입). 여기서는 값만 계산한다

// 정수. 넘침은 C# 처럼 감싼다(가장 큰 정수 + 1 은 가장 작은 정수)
inline int64_t IntAdd(int64_t a, int64_t b) {
    return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b));
}
inline int64_t IntSub(int64_t a, int64_t b) {
    return static_cast<int64_t>(static_cast<uint64_t>(a) - static_cast<uint64_t>(b));
}
inline int64_t IntMul(int64_t a, int64_t b) {
    return static_cast<int64_t>(static_cast<uint64_t>(a) * static_cast<uint64_t>(b));
}
inline int64_t IntNeg(int64_t a) { return IntSub(0, a); }

// 0 쪽으로 자른다(-7 / 2 는 -3). 나머지의 부호는 나뉘는 수를 따른다(-7 % 3 은 -1). 0 으로 나누면 오류 메시지를 돌려준다
std::optional<std::string> IntDiv(int64_t a, int64_t b, int64_t& out);
std::optional<std::string> IntMod(int64_t a, int64_t b, int64_t& out);

// 실수 나머지. 나머지 실수 연산은 C++ 연산자 그대로다(IEEE 754: 0 으로 나누면 inf)
double FloatMod(double a, double b);

// 쿼터니언 곱(해밀턴 곱)과 3차원 벡터 회전
inline Quat QuatMul(const Quat& a, const Quat& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

inline Vec3 QuatRotate(const Quat& q, const Vec3& v) {
    float tx = q.y * v.z - q.z * v.y + q.w * v.x;
    float ty = q.z * v.x - q.x * v.z + q.w * v.y;
    float tz = q.x * v.y - q.y * v.x + q.w * v.z;
    return {
        v.x + 2.0f * (q.y * tz - q.z * ty),
        v.y + 2.0f * (q.z * tx - q.x * tz),
        v.z + 2.0f * (q.x * ty - q.y * tx),
    };
}

// 벡터·색상·쿼터니언 인라인 연산. VM 실행과 상수 접기가 같은 규칙을 공유한다
inline void EvalAddV(const Value& a, const Value& b, Value& out) {
    switch (a.type) {
        case ValueType::Vec2: out = Value::Vec2(a.vec2.x + b.vec2.x, a.vec2.y + b.vec2.y); break;
        case ValueType::Vec3:
            out = Value::Vec3(a.vec3.x + b.vec3.x, a.vec3.y + b.vec3.y, a.vec3.z + b.vec3.z);
            break;
        case ValueType::Vec4:
            out = Value::Vec4(a.vec4.x + b.vec4.x, a.vec4.y + b.vec4.y, a.vec4.z + b.vec4.z, a.vec4.w + b.vec4.w);
            break;
        case ValueType::Color:
            out = Value::Color(a.color.r + b.color.r, a.color.g + b.color.g, a.color.b + b.color.b,
                               a.color.a + b.color.a);
            break;
        default: LOOM_UNREACHABLE("ADDV 에 맞지 않는 타입이다");
    }
}

inline void EvalSubV(const Value& a, const Value& b, Value& out) {
    switch (a.type) {
        case ValueType::Vec2: out = Value::Vec2(a.vec2.x - b.vec2.x, a.vec2.y - b.vec2.y); break;
        case ValueType::Vec3:
            out = Value::Vec3(a.vec3.x - b.vec3.x, a.vec3.y - b.vec3.y, a.vec3.z - b.vec3.z);
            break;
        case ValueType::Vec4:
            out = Value::Vec4(a.vec4.x - b.vec4.x, a.vec4.y - b.vec4.y, a.vec4.z - b.vec4.z, a.vec4.w - b.vec4.w);
            break;
        case ValueType::Color:
            out = Value::Color(a.color.r - b.color.r, a.color.g - b.color.g, a.color.b - b.color.b,
                               a.color.a - b.color.a);
            break;
        default: LOOM_UNREACHABLE("SUBV 에 맞지 않는 타입이다");
    }
}

inline void EvalMulVS(const Value& a, const Value& b, Value& out) {
    float s = static_cast<float>(b.number);
    switch (a.type) {
        case ValueType::Vec2: out = Value::Vec2(a.vec2.x * s, a.vec2.y * s); break;
        case ValueType::Vec3: out = Value::Vec3(a.vec3.x * s, a.vec3.y * s, a.vec3.z * s); break;
        case ValueType::Vec4: out = Value::Vec4(a.vec4.x * s, a.vec4.y * s, a.vec4.z * s, a.vec4.w * s); break;
        case ValueType::Color:
            out = Value::Color(a.color.r * s, a.color.g * s, a.color.b * s, a.color.a * s);
            break;
        default: LOOM_UNREACHABLE("MULVS 에 맞지 않는 타입이다");
    }
}

inline void EvalDivVS(const Value& a, const Value& b, Value& out) {
    float s = static_cast<float>(b.number);
    switch (a.type) {
        case ValueType::Vec2: out = Value::Vec2(a.vec2.x / s, a.vec2.y / s); break;
        case ValueType::Vec3: out = Value::Vec3(a.vec3.x / s, a.vec3.y / s, a.vec3.z / s); break;
        case ValueType::Vec4: out = Value::Vec4(a.vec4.x / s, a.vec4.y / s, a.vec4.z / s, a.vec4.w / s); break;
        case ValueType::Color:
            out = Value::Color(a.color.r / s, a.color.g / s, a.color.b / s, a.color.a / s);
            break;
        default: LOOM_UNREACHABLE("DIVVS 에 맞지 않는 타입이다");
    }
}

inline void EvalMulV(const Value& a, const Value& b, Value& out) {
    if (a.type == ValueType::Color && b.type == ValueType::Color) {
        out = Value::Color(a.color.r * b.color.r, a.color.g * b.color.g, a.color.b * b.color.b, a.color.a * b.color.a);
    } else if (a.type == ValueType::Quat && b.type == ValueType::Quat) {
        out = Value::Quat(QuatMul(a.quat, b.quat));
    } else if (a.type == ValueType::Quat && b.type == ValueType::Vec3) {
        out = Value::Vec3(QuatRotate(a.quat, b.vec3));
    } else {
        LOOM_UNREACHABLE("MULV 에 맞지 않는 타입이다");
    }
}

inline void EvalNegV(const Value& v, Value& out) {
    switch (v.type) {
        case ValueType::Vec2: out = Value::Vec2(-v.vec2.x, -v.vec2.y); break;
        case ValueType::Vec3: out = Value::Vec3(-v.vec3.x, -v.vec3.y, -v.vec3.z); break;
        case ValueType::Vec4: out = Value::Vec4(-v.vec4.x, -v.vec4.y, -v.vec4.z, -v.vec4.w); break;
        case ValueType::Quat: out = Value::Quat(-v.quat.x, -v.quat.y, -v.quat.z, -v.quat.w); break;
        default: LOOM_UNREACHABLE("NEGV 에 맞지 않는 타입이다");
    }
}

// 타입별 명령 하나를 값으로 계산한다. 상수 접기가 쓴다(VM 은 명령마다 위 함수를 바로 부른다).
// 이항: ADDI…MODI, ADDF…MODF, LTI LEI LTF LEF, EQ NE. 단항: NEGI NEGF NOT. 실패하면 오류 메시지를 돌려준다
std::optional<std::string> EvaluateBinary(Op op, const Value& a, const Value& b, Value& out);
std::optional<std::string> EvaluateUnary(Op op, const Value& v, Value& out);

}  // namespace loom
