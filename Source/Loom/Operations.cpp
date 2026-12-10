#include "Loom/Operations.h"

#include <cmath>
#include <limits>

#include "Loom/Assert.h"

namespace loom {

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
        case Op::AddV: EvalAddV(a, b, out); return std::nullopt;
        case Op::SubV: EvalSubV(a, b, out); return std::nullopt;
        case Op::MulVS: EvalMulVS(a, b, out); return std::nullopt;
        case Op::DivVS: EvalDivVS(a, b, out); return std::nullopt;
        case Op::MulV: EvalMulV(a, b, out); return std::nullopt;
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
        case Op::NegV: EvalNegV(v, out); break;
        case Op::Not: out = Value::Bool(!v.boolean); break;
        default: LOOM_UNREACHABLE("단항 연산 명령이 아니다");
    }
    return std::nullopt;
}

}  // namespace loom
