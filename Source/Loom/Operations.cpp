#include "Loom/Operations.h"

#include <cmath>
#include <limits>

#include "Loom/Assert.h"

namespace loom {

// C++ 의 부호 있는 정수 넘침은 정의되지 않은 동작이라 부호 없는 정수로 계산한다
int64_t IntAdd(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b)); }
int64_t IntSub(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) - static_cast<uint64_t>(b)); }
int64_t IntMul(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) * static_cast<uint64_t>(b)); }
int64_t IntNeg(int64_t a) { return IntSub(0, a); }

std::optional<std::string> IntDiv(int64_t a, int64_t b, int64_t& out) {
    if (b == 0) {
        return "정수를 0으로 나눴다";
    }
    // 가장 작은 정수 / -1 은 넘친다. 감싸면 가장 작은 정수 그대로다(C++ 에서는 정의되지 않은 동작이라 따로 둔다)
    out = a == std::numeric_limits<int64_t>::min() && b == -1 ? a : a / b;
    return std::nullopt;
}

std::optional<std::string> IntMod(int64_t a, int64_t b, int64_t& out) {
    if (b == 0) {
        return "정수를 0으로 나눴다";
    }
    out = b == -1 ? 0 : a % b;
    return std::nullopt;
}

double FloatMod(double a, double b) { return std::fmod(a, b); }

Quat QuatMul(const Quat& a, const Quat& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

Vec3 QuatRotate(const Quat& q, const Vec3& v) {
    // v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v)
    float tx = q.y * v.z - q.z * v.y + q.w * v.x;
    float ty = q.z * v.x - q.x * v.z + q.w * v.y;
    float tz = q.x * v.y - q.y * v.x + q.w * v.z;
    return {
        v.x + 2.0f * (q.y * tz - q.z * ty),
        v.y + 2.0f * (q.z * tx - q.x * tz),
        v.z + 2.0f * (q.x * ty - q.y * tx),
    };
}

// VM 이항 연산 공통 평가기. 컴파일러 상수 접기와 VM 실행이 같은 규칙을 공유한다
std::optional<std::string> EvaluateBinary(Op op, const Value& a, const Value& b, Value& out) {
    int64_t r = 0;
    switch (op) {
        case Op::AddI: out = Value::Int(IntAdd(a.integer, b.integer)); return std::nullopt;
        case Op::SubI: out = Value::Int(IntSub(a.integer, b.integer)); return std::nullopt;
        case Op::MulI: out = Value::Int(IntMul(a.integer, b.integer)); return std::nullopt;
        case Op::DivI:
            if (std::optional<std::string> error = IntDiv(a.integer, b.integer, r)) {
                return error;
            }
            out = Value::Int(r);
            return std::nullopt;
        case Op::ModI:
            if (std::optional<std::string> error = IntMod(a.integer, b.integer, r)) {
                return error;
            }
            out = Value::Int(r);
            return std::nullopt;
        case Op::AddF: out = Value::Float(a.number + b.number); return std::nullopt;
        case Op::SubF: out = Value::Float(a.number - b.number); return std::nullopt;
        case Op::MulF: out = Value::Float(a.number * b.number); return std::nullopt;
        case Op::DivF: out = Value::Float(a.number / b.number); return std::nullopt;
        case Op::ModF: out = Value::Float(FloatMod(a.number, b.number)); return std::nullopt;
        case Op::AddV:
            switch (a.type) {
                case ValueType::Vec2: out = Value::Vec2(a.vec2.x + b.vec2.x, a.vec2.y + b.vec2.y); break;
                case ValueType::Vec3:
                    out = Value::Vec3(a.vec3.x + b.vec3.x, a.vec3.y + b.vec3.y, a.vec3.z + b.vec3.z);
                    break;
                case ValueType::Vec4:
                    out = Value::Vec4(a.vec4.x + b.vec4.x, a.vec4.y + b.vec4.y, a.vec4.z + b.vec4.z,
                                      a.vec4.w + b.vec4.w);
                    break;
                case ValueType::Color:
                    out = Value::Color(a.color.r + b.color.r, a.color.g + b.color.g, a.color.b + b.color.b,
                                       a.color.a + b.color.a);
                    break;
                default: LOOM_UNREACHABLE("ADDV 에 맞지 않는 타입이다");
            }
            return std::nullopt;
        case Op::SubV:
            switch (a.type) {
                case ValueType::Vec2: out = Value::Vec2(a.vec2.x - b.vec2.x, a.vec2.y - b.vec2.y); break;
                case ValueType::Vec3:
                    out = Value::Vec3(a.vec3.x - b.vec3.x, a.vec3.y - b.vec3.y, a.vec3.z - b.vec3.z);
                    break;
                case ValueType::Vec4:
                    out = Value::Vec4(a.vec4.x - b.vec4.x, a.vec4.y - b.vec4.y, a.vec4.z - b.vec4.z,
                                      a.vec4.w - b.vec4.w);
                    break;
                case ValueType::Color:
                    out = Value::Color(a.color.r - b.color.r, a.color.g - b.color.g, a.color.b - b.color.b,
                                       a.color.a - b.color.a);
                    break;
                default: LOOM_UNREACHABLE("SUBV 에 맞지 않는 타입이다");
            }
            return std::nullopt;
        case Op::MulVS: {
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
            return std::nullopt;
        }
        case Op::DivVS: {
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
            return std::nullopt;
        }
        case Op::MulV:
            if (a.type == ValueType::Color && b.type == ValueType::Color) {
                out = Value::Color(a.color.r * b.color.r, a.color.g * b.color.g, a.color.b * b.color.b,
                                   a.color.a * b.color.a);
            } else if (a.type == ValueType::Quat && b.type == ValueType::Quat) {
                out = Value::Quat(QuatMul(a.quat, b.quat));
            } else if (a.type == ValueType::Quat && b.type == ValueType::Vec3) {
                out = Value::Vec3(QuatRotate(a.quat, b.vec3));
            } else {
                LOOM_UNREACHABLE("MULV 에 맞지 않는 타입이다");
            }
            return std::nullopt;
        case Op::LtI: out = Value::Bool(a.integer < b.integer); return std::nullopt;
        case Op::LeI: out = Value::Bool(a.integer <= b.integer); return std::nullopt;
        case Op::LtF: out = Value::Bool(a.number < b.number); return std::nullopt;
        case Op::LeF: out = Value::Bool(a.number <= b.number); return std::nullopt;
        case Op::Eq: out = Value::Bool(ValuesEqual(a, b)); return std::nullopt;
        case Op::Ne: out = Value::Bool(!ValuesEqual(a, b)); return std::nullopt;
        default: LOOM_UNREACHABLE("이항 연산 명령이 아니다");
    }
}

std::optional<std::string> EvaluateUnary(Op op, const Value& v, Value& out) {
    switch (op) {
        case Op::NegI: out = Value::Int(IntNeg(v.integer)); break;
        case Op::NegF: out = Value::Float(-v.number); break;
        case Op::NegV:
            switch (v.type) {
                case ValueType::Vec2: out = Value::Vec2(-v.vec2.x, -v.vec2.y); break;
                case ValueType::Vec3: out = Value::Vec3(-v.vec3.x, -v.vec3.y, -v.vec3.z); break;
                case ValueType::Vec4: out = Value::Vec4(-v.vec4.x, -v.vec4.y, -v.vec4.z, -v.vec4.w); break;
                case ValueType::Quat: out = Value::Quat(-v.quat.x, -v.quat.y, -v.quat.z, -v.quat.w); break;
                default: LOOM_UNREACHABLE("NEGV 에 맞지 않는 타입이다");
            }
            break;
        case Op::Not: out = Value::Bool(!v.boolean); break;
        default: LOOM_UNREACHABLE("단항 연산 명령이 아니다");
    }
    return std::nullopt;
}

}  // namespace loom
