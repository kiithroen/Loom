#include "Loom/Operations.h"

#include <cmath>
#include <limits>
#include <stdexcept>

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
            out = Value::Vec2(a.vec2.x + b.vec2.x, a.vec2.y + b.vec2.y);
            return std::nullopt;
        case Op::SubV:
            out = Value::Vec2(a.vec2.x - b.vec2.x, a.vec2.y - b.vec2.y);
            return std::nullopt;
        case Op::MulVS: {
            float s = static_cast<float>(b.number);
            out = Value::Vec2(a.vec2.x * s, a.vec2.y * s);
            return std::nullopt;
        }
        case Op::DivVS: {
            float s = static_cast<float>(b.number);
            out = Value::Vec2(a.vec2.x / s, a.vec2.y / s);
            return std::nullopt;
        }
        case Op::LtI: out = Value::Bool(a.integer < b.integer); return std::nullopt;
        case Op::LeI: out = Value::Bool(a.integer <= b.integer); return std::nullopt;
        case Op::LtF: out = Value::Bool(a.number < b.number); return std::nullopt;
        case Op::LeF: out = Value::Bool(a.number <= b.number); return std::nullopt;
        case Op::Eq: out = Value::Bool(ValuesEqual(a, b)); return std::nullopt;
        case Op::Ne: out = Value::Bool(!ValuesEqual(a, b)); return std::nullopt;
        default: throw std::logic_error("이항 연산 명령이 아니다");
    }
}

std::optional<std::string> EvaluateUnary(Op op, const Value& v, Value& out) {
    switch (op) {
        case Op::NegI: out = Value::Int(IntNeg(v.integer)); break;
        case Op::NegF: out = Value::Float(-v.number); break;
        case Op::NegV: out = Value::Vec2(-v.vec2.x, -v.vec2.y); break;
        case Op::Not: out = Value::Bool(!v.boolean); break;
        default: throw std::logic_error("단항 연산 명령이 아니다");
    }
    return std::nullopt;
}

}  // namespace loom
