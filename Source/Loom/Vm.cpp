#include "Loom/Vm.h"

#include <format>
#include <optional>
#include <string>
#include <vector>

#include "Loom/Operations.h"

namespace loom {

RunResult Execute(const Proto& proto, const PrintSink& print) {
    std::vector<Value> registers(proto.maxRegisters);
    Value* R = registers.data();
    const Value* K = proto.constants.data();

    // 명령 해석 고리. 꺼내고(fetch) → 가르고(decode) → 한다(execute).
    // pc 는 꺼낸 직후 다음 명령을 가리킨다. 점프 거리 sBx 는 그 다음 명령에서부터 잰다
    size_t pc = 0;
    for (;;) {
        Instruction i = proto.code[pc++];
        Op op = GetOp(i);
        int a = GetA(i);
        std::optional<std::string> error;

        switch (op) {
            case Op::Move: R[a] = R[GetB(i)]; break;
            case Op::LoadK: R[a] = K[GetBx(i)]; break;
            case Op::LoadNil: R[a] = Value::Nil(); break;
            case Op::LoadBool: R[a] = Value::Bool(GetB(i) != 0); break;
            // 연산 규칙은 Operations.cpp 한 곳에 있다. 컴파일러의 상수 접기도 같은 함수를 부른다
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Div:
            case Op::Mod:
            case Op::Eq:
            case Op::Ne:
            case Op::Lt:
            case Op::Le: error = EvaluateBinary(op, R[GetB(i)], R[GetC(i)], R[a]); break;
            case Op::Neg:
            case Op::Not: error = EvaluateUnary(op, R[GetB(i)], R[a]); break;
            case Op::Jmp: pc += GetSBx(i); break;
            case Op::JmpF:
            case Op::JmpT: {
                // 조건은 bool 이어야 한다. 다른 값의 참·거짓을 짐작하지 않는다
                const Value& v = R[a];
                if (v.type != ValueType::Bool) {
                    error = std::format("조건은 bool 이어야 한다(받은 값: {})", TypeName(v.type));
                } else if (v.boolean == (op == Op::JmpT)) {
                    pc += GetSBx(i);
                }
                break;
            }
            case Op::Check: {
                // 값이 타입 B 인지 본다(타입을 적은 변수, && || 의 오른쪽). float 자리에 온 int 는 실수로 바꾼다(C# 의 암시적 변환)
                ValueType want = static_cast<ValueType>(GetB(i));
                Value& v = R[a];
                if (want == ValueType::Float && v.type == ValueType::Int) {
                    v = Value::Float(static_cast<double>(v.integer));
                } else if (v.type != want) {
                    error = std::format("타입이 맞지 않는다(기대: {}, 받은 값: {})", TypeName(want), TypeName(v.type));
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
            const SourcePos& at = proto.positions[pc - 1];
            return {false, {}, {at.line, at.column, *error}};
        }
    }
}

}  // namespace loom
