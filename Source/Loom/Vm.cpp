#include "Loom/Vm.h"

#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace loom {
namespace {

const char* OpSymbol(Op op) {
    switch (op) {
        case Op::Add: return "+";
        case Op::Sub: return "-";
        case Op::Mul: return "*";
        case Op::Div: return "/";
        case Op::Mod: return "%";
        case Op::Lt: return "<";
        case Op::Le: return "<=";
        default: return "?";
    }
}

// 정수 넘침은 C# 처럼 감싼다. C++ 의 부호 있는 정수 넘침은 정의되지 않은 동작이라 부호 없는 정수로 계산한다
int64_t WrapAdd(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) + static_cast<uint64_t>(b)); }
int64_t WrapSub(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) - static_cast<uint64_t>(b)); }
int64_t WrapMul(int64_t a, int64_t b) { return static_cast<int64_t>(static_cast<uint64_t>(a) * static_cast<uint64_t>(b)); }

// 영어 타입 이름 뒤에는 조사를 붙이지 않는다(발음에 따라 와/과가 갈린다). 식 모양으로 보인다: "계산할 수 없다: string - int"
std::string TypeError(Op op, const Value& a, const Value& b) {
    const char* verb = op == Op::Lt || op == Op::Le ? "비교할" : "계산할";
    return std::format("{} 수 없다: {} {} {}", verb, TypeName(a.type), OpSymbol(op), TypeName(b.type));
}

// 산술 연산(+ - * / %). 실패하면 오류 메시지를 돌려준다
// 문자열 잇기는 없다. VM 은 새 문자열을 만들지 않는다(Docs/language.md "값과 타입")
std::optional<std::string> Arithmetic(Op op, const Value& a, const Value& b, Value& out) {
    if (!a.IsNumber() || !b.IsNumber()) {
        return TypeError(op, a, b);
    }
    // 둘 다 정수면 정수로, 하나라도 실수면 실수로 계산한다
    if (a.type == ValueType::Int && b.type == ValueType::Int) {
        int64_t x = a.integer;
        int64_t y = b.integer;
        constexpr int64_t kMin = std::numeric_limits<int64_t>::min();
        switch (op) {
            case Op::Add: out = Value::Int(WrapAdd(x, y)); break;
            case Op::Sub: out = Value::Int(WrapSub(x, y)); break;
            case Op::Mul: out = Value::Int(WrapMul(x, y)); break;
            case Op::Div:
                if (y == 0) return "정수를 0으로 나눴다";
                out = Value::Int(x == kMin && y == -1 ? kMin : x / y);  // 0 쪽으로 자른다(C# 과 같다)
                break;
            case Op::Mod:
                if (y == 0) return "정수를 0으로 나눴다";
                out = Value::Int(y == -1 ? 0 : x % y);  // 부호는 나뉘는 수를 따른다(C# 과 같다)
                break;
            default: break;
        }
        return std::nullopt;
    }
    double x = a.AsDouble();
    double y = b.AsDouble();
    switch (op) {
        case Op::Add: out = Value::Float(x + y); break;
        case Op::Sub: out = Value::Float(x - y); break;
        case Op::Mul: out = Value::Float(x * y); break;
        case Op::Div: out = Value::Float(x / y); break;  // 0으로 나누면 IEEE 754 대로 inf·nan
        case Op::Mod: out = Value::Float(std::fmod(x, y)); break;
        default: break;
    }
    return std::nullopt;
}

// < <=. 수끼리만 비교한다
std::optional<std::string> Compare(Op op, const Value& a, const Value& b, Value& out) {
    if (!a.IsNumber() || !b.IsNumber()) {
        return TypeError(op, a, b);
    }
    bool result = false;
    if (a.type == ValueType::Int && b.type == ValueType::Int) {
        result = op == Op::Lt ? a.integer < b.integer : a.integer <= b.integer;
    } else {
        result = op == Op::Lt ? a.AsDouble() < b.AsDouble() : a.AsDouble() <= b.AsDouble();
    }
    out = Value::Bool(result);
    return std::nullopt;
}

}  // namespace

RunResult Execute(const Proto& proto, const PrintSink& print) {
    std::vector<Value> registers(proto.maxRegisters);
    Value* R = registers.data();
    const Value* K = proto.constants.data();

    // 명령 해석 고리. 꺼내고(fetch) → 가르고(decode) → 한다(execute)
    for (size_t pc = 0;; pc++) {
        Instruction i = proto.code[pc];
        Op op = GetOp(i);
        int a = GetA(i);
        std::optional<std::string> error;

        switch (op) {
            case Op::Move: R[a] = R[GetB(i)]; break;
            case Op::LoadK: R[a] = K[GetBx(i)]; break;
            case Op::LoadNil: R[a] = Value::Nil(); break;
            case Op::LoadBool: R[a] = Value::Bool(GetB(i) != 0); break;
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Div:
            case Op::Mod: error = Arithmetic(op, R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::Neg: {
                const Value& v = R[GetB(i)];
                if (v.type == ValueType::Int) {
                    R[a] = Value::Int(WrapSub(0, v.integer));
                } else if (v.type == ValueType::Float) {
                    R[a] = Value::Float(-v.number);
                } else {
                    error = std::format("계산할 수 없다: -{}", TypeName(v.type));
                }
                break;
            }
            case Op::Not: {
                const Value& v = R[GetB(i)];
                if (v.type != ValueType::Bool) {
                    error = std::format("'!' 는 bool 에만 쓴다(받은 값: {})", TypeName(v.type));
                } else {
                    R[a] = Value::Bool(!v.boolean);
                }
                break;
            }
            case Op::Eq: R[a] = Value::Bool(ValuesEqual(R[GetB(i)], R[GetC(i)])); break;
            case Op::Ne: R[a] = Value::Bool(!ValuesEqual(R[GetB(i)], R[GetC(i)])); break;
            case Op::Lt:
            case Op::Le: error = Compare(op, R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::Check: {
                // 타입을 적은 변수에 넣은 값을 본다. float 자리에 온 int 는 실수로 바꾼다(C# 의 암시적 변환)
                ValueType want = static_cast<ValueType>(GetB(i));
                Value& v = R[a];
                if (want == ValueType::Float && v.type == ValueType::Int) {
                    v = Value::Float(static_cast<double>(v.integer));
                } else if (v.type != want) {
                    error = std::format("{} 변수에 넣을 수 없는 값이다: {}", TypeName(want), TypeName(v.type));
                }
                break;
            }
            case Op::Print:
                if (print) {
                    print(R[a]);
                }
                break;
            case Op::Return: return {true, R[a], {}};
        }

        if (error) {
            const SourcePos& at = proto.positions[pc];
            return {false, {}, {at.line, at.column, *error}};
        }
    }
}

}  // namespace loom
